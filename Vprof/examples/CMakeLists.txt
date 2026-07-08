# Vprof examples

set(options -std=gnu11 -O2 -g -Wall -Wextra)

# Add libraries used by example code
add_library(worker worker.c)
target_link_libraries(worker ${PROJECT_NAME} Openflame::headers Loom::loom)
target_compile_options(worker PRIVATE ${options})

add_library(bcast broadcast.c)
target_link_libraries(bcast ${PROJECT_NAME} MppUtil::MppUtil Loom::loom)
target_compile_options(bcast PRIVATE ${options})

# Benchmark application for testing vprof performance
add_executable(bench bench.c)
target_link_libraries(bench ${PROJECT_NAME} Openflame::headers Loom::loom Actimer::actimer)
target_compile_options(bench PRIVATE ${options})

# Add basic driver
add_executable(driver driver.c)
target_link_libraries(driver ${PROJECT_NAME} worker loom)
target_compile_options(driver PRIVATE ${options})

# Add multithreaded drivers
add_executable(driver_loom driver_loom.c)
target_link_libraries(driver_loom ${PROJECT_NAME} MppUtil::MppUtil Loom::loom)
target_compile_options(driver_loom PRIVATE ${options})

find_package(OpenMP)
if(OpenMP_FOUND)
    # Add OpenMP example code
    add_executable(driver_openmp driver_openmp.c)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${OpenMP_C_FLAGS}")
    target_link_libraries(driver_openmp ${PROJECT_NAME})
    target_compile_options(driver_openmp PRIVATE ${options})
endif()

# Add multiprocess drivers (mpp_utilV4 and, if available, shmem)
add_executable(driver_mpputil driver_mpputil.c)
target_link_libraries(driver_mpputil MppUtil::Prof bcast worker)
target_compile_options(driver_mpputil PRIVATE ${options})

find_package(Shmem)
if(NOT Shmem_FOUND)
    message(STATUS "Shmem not found; skipping driver_shmem")
else()
    add_executable(driver_shmem driver_shmem.c)
    target_link_libraries(driver_shmem ${PROJECT_NAME} Shmem::shmem)
    target_compile_options(driver_shmem PRIVATE ${options})
endif()
