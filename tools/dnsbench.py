#!/usr/bin/env python3
"""Carga e latência de um servidor DNS por UDP (só biblioteca padrão).

Ex.: python3 tools/dnsbench.py --server 192.168.0.200 --qps 200 --seconds 30
"""
import argparse, asyncio, random, struct, time

DEFAULT_NAMES = ["doubleclick.net", "googleads.g.doubleclick.net", "github.com", "google.com", "uol.com.br",
                 "globo.com", "wikipedia.org", "taboola.com", "cloudflare.com", "youtube.com"]


def build_query(name, qid, qtype=1):
    q = struct.pack(">HHHHHH", qid, 0x0100, 1, 0, 0, 0)
    for label in name.strip(".").split("."):
        q += bytes([len(label)]) + label.encode()
    return q + b"\x00" + struct.pack(">HH", qtype, 1)


class Proto(asyncio.DatagramProtocol):
    def __init__(self):
        self.waiting = {}

    def datagram_received(self, data, addr):
        if len(data) < 12:
            return
        qid = struct.unpack(">H", data[:2])[0]
        fut = self.waiting.pop(qid, None)
        if fut and not fut.done():
            fut.set_result((time.perf_counter(), data[3] & 0x0F))


async def main(a):
    names = DEFAULT_NAMES
    if a.names:
        names = [l.strip() for l in open(a.names) if l.strip() and not l.startswith("#")]
    loop = asyncio.get_running_loop()
    transport, proto = await loop.create_datagram_endpoint(Proto, remote_addr=(a.server, 53))
    lat, rcodes, lost, tasks = [], {}, 0, []

    async def one(qid, name):
        nonlocal lost
        fut = loop.create_future()
        proto.waiting[qid] = fut
        t0 = time.perf_counter()
        transport.sendto(build_query(name, qid, random.choice([1, 1, 1, 28])))
        try:
            t1, rc = await asyncio.wait_for(fut, a.timeout)
            lat.append((t1 - t0) * 1000)
            rcodes[rc] = rcodes.get(rc, 0) + 1
        except asyncio.TimeoutError:
            proto.waiting.pop(qid, None)
            lost += 1

    total = int(a.qps * a.seconds)
    start = time.perf_counter()
    for i in range(total):
        target = start + i / a.qps
        delay = target - time.perf_counter()
        if delay > 0:
            await asyncio.sleep(delay)
        tasks.append(asyncio.create_task(one(i & 0xFFFF, random.choice(names))))
    await asyncio.gather(*tasks)
    transport.close()
    lat.sort()
    pct = lambda p: lat[min(len(lat) - 1, int(len(lat) * p))] if lat else float("nan")
    print(f"enviadas={total} respondidas={len(lat)} perdidas={lost} ({100.0 * lost / max(total, 1):.2f}%)")
    print(f"latencia ms: p50={pct(0.5):.1f} p95={pct(0.95):.1f} p99={pct(0.99):.1f} max={lat[-1] if lat else 0:.1f}")
    print("rcodes:", {({0: 'NOERROR', 2: 'SERVFAIL', 3: 'NXDOMAIN'}.get(k, k)): v for k, v in sorted(rcodes.items())})


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--server", required=True)
    p.add_argument("--qps", type=float, default=50)
    p.add_argument("--seconds", type=float, default=10)
    p.add_argument("--timeout", type=float, default=2.0)
    p.add_argument("--names", help="arquivo com um domínio por linha")
    asyncio.run(main(p.parse_args()))
