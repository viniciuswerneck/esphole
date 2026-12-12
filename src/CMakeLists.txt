FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.cpp ${CMAKE_SOURCE_DIR}/lib/core/*.cpp)
idf_component_register(SRCS ${app_sources}
                       INCLUDE_DIRS "." "${CMAKE_SOURCE_DIR}/lib/core"
                       PRIV_REQUIRES fatfs sdmmc
                       EMBED_FILES "${CMAKE_SOURCE_DIR}/web/index.html.gz")
