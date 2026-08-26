cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# idf.py defaults to CCACHE_ENABLE=False; keep incremental builds fast.
set(CCACHE_ENABLE ON CACHE BOOL "Use ccache for incremental builds" FORCE)

project(wtgb_timer)
