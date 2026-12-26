# The original variables are considered only in compatibility builds.
function(graft_seed_legacy_option old current type)
    if(DEFINED ${old} AND NOT DEFINED ${current})
        set(${current} "${${old}}" CACHE ${type} "Initialized from ${old}")
    endif()
endfunction()

function(graft_seed_legacy_options)
    graft_seed_legacy_option(STL_ENABLE_CUDA GRAFT_ENABLE_CUDA BOOL)
    graft_seed_legacy_option(STL_BUILD_TESTS GRAFT_BUILD_TESTS BOOL)
    graft_seed_legacy_option(STL_CUDA_ARCHITECTURES GRAFT_CUDA_ARCHITECTURES STRING)
    graft_seed_legacy_option(STL_ENABLE_AUTHOR GRAFT_ENABLE_STL_ADAPTER BOOL)
    graft_seed_legacy_option(STL_AUTHOR_DIR GRAFT_STL_SOURCE_DIR PATH)
    graft_seed_legacy_option(STL_BOOST_INCLUDE GRAFT_STL_BOOST_INCLUDE PATH)
endfunction()

function(graft_add_legacy_archive target old_name)
    add_library(${old_name} ALIAS ${target})
    add_custom_target(copy_${old_name}
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${target}>"
            "$<TARGET_FILE_DIR:${target}>/${CMAKE_STATIC_LIBRARY_PREFIX}${old_name}${CMAKE_STATIC_LIBRARY_SUFFIX}"
        DEPENDS ${target}
        VERBATIM)
    add_dependencies(stl copy_${old_name})
endfunction()

function(graft_enable_legacy_interfaces)
    target_include_directories(graft_cpu PUBLIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include")
    set(legacy_cli "$<TARGET_FILE_DIR:graft>/stl${CMAKE_EXECUTABLE_SUFFIX}")
    add_custom_target(stl ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:graft>" "${legacy_cli}"
        DEPENDS graft
        VERBATIM)
    graft_add_legacy_archive(graft_cpu stl_cpu)
    if(TARGET graft_gpu)
        graft_add_legacy_archive(graft_gpu stl_gpu)
    endif()
    if(TARGET graft_stl_upstream)
        graft_add_legacy_archive(graft_stl_upstream stl_author_external)
    endif()
    set(graft_legacy_cli_test_arg "${legacy_cli}" PARENT_SCOPE)
endfunction()
