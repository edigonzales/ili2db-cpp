# Ili2dbPackaging.cmake — install rules and CMake package metadata.
#
# The exported package (ili2dbConfig.cmake) references the dependency targets
# ilic::core / iox::ilic by name. The generated config resolves the installed
# ilic and iox packages before importing the ili2db targets. Source-based
# consumers continue to use the pinned fallback from Ili2dbBaseline.cmake.

include_guard(GLOBAL)

function(ili2db_configure_packaging)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(_ili2db_install_targets
        ili2db-core ili2db-model ili2db-mapping ili2db-schema ili2db-db
        ili2db-metadata ili2db-iox-core ili2db-geometry ili2db-transfer)
    if(ILI2DB_ENABLE_GPKG)
        list(APPEND _ili2db_install_targets ili2db-gpkg)
    endif()
    if(ILI2DB_ENABLE_POSTGRES)
        list(APPEND _ili2db_install_targets ili2db-postgres)
    endif()
    if(ILI2DB_BUILD_CLI)
        list(APPEND _ili2db_install_targets
            ili2db-cli-common ili2pg ili2gpkg ili2db)
    endif()

    # Publish a stable package namespace for find_package(ili2db CONFIG).
    set_target_properties(ili2db-core PROPERTIES EXPORT_NAME core)
    set_target_properties(ili2db-model PROPERTIES EXPORT_NAME model)
    set_target_properties(ili2db-mapping PROPERTIES EXPORT_NAME mapping)
    set_target_properties(ili2db-schema PROPERTIES EXPORT_NAME schema)
    set_target_properties(ili2db-db PROPERTIES EXPORT_NAME db)
    set_target_properties(ili2db-metadata PROPERTIES EXPORT_NAME metadata)
    set_target_properties(ili2db-iox-core PROPERTIES EXPORT_NAME iox-core)
    set_target_properties(ili2db-geometry PROPERTIES EXPORT_NAME geometry)
    set_target_properties(ili2db-transfer PROPERTIES EXPORT_NAME transfer)
    if(ILI2DB_ENABLE_GPKG)
        set_target_properties(ili2db-gpkg PROPERTIES EXPORT_NAME gpkg)
    endif()
    if(ILI2DB_ENABLE_POSTGRES)
        set_target_properties(ili2db-postgres PROPERTIES EXPORT_NAME postgres)
    endif()
    if(ILI2DB_BUILD_CLI)
        set_target_properties(ili2db-cli-common PROPERTIES EXPORT_NAME cli-common)
    endif()

    install(TARGETS ${_ili2db_install_targets}
        EXPORT ili2dbTargets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )

    install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/ili2db"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        FILES_MATCHING PATTERN "*.h"
    )
    install(FILES
        "${ILI2DB_GENERATED_DIR}/ili2db/core/Version.h"
        "${ILI2DB_GENERATED_DIR}/ili2db/core/Config.h"
        "${ILI2DB_GENERATED_DIR}/ili2db/core/DependencyInfo.h"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/ili2db/core"
    )

    set(_ili2db_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ili2db")
    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/cmake/ili2dbConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/cmake/ili2dbConfig.cmake"
        INSTALL_DESTINATION "${_ili2db_package_dir}"
    )
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/cmake/ili2dbConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion
    )

    install(EXPORT ili2dbTargets
        FILE ili2dbTargets.cmake
        NAMESPACE ili2db::
        DESTINATION "${_ili2db_package_dir}"
    )
    install(FILES
        "${PROJECT_BINARY_DIR}/cmake/ili2dbConfig.cmake"
        "${PROJECT_BINARY_DIR}/cmake/ili2dbConfigVersion.cmake"
        DESTINATION "${_ili2db_package_dir}"
    )

    # Installed-package consumer test (phase 0 exit criterion): configure,
    # build and run a separate test project against the installed package.
    if(ILI2DB_BUILD_TESTS)
        add_test(
            NAME ili2db_installed_package_consumer
            COMMAND "${CMAKE_COMMAND}"
                "-DILI2DB_BUILD_DIR=${PROJECT_BINARY_DIR}"
                "-DILI2DB_CONSUMER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/test/consumer"
                "-DILI2DB_TEST_ROOT=${PROJECT_BINARY_DIR}/consumer-test"
                "-DILI2DB_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
                "-DILI2DB_CONSUMER_ILIC_GIT_TAG=${ILI2DB_ILIC_GIT_TAG}"
                "-DILI2DB_CONSUMER_IOX_GIT_TAG=${ILI2DB_IOX_GIT_TAG}"
                "-DILI2DB_CONSUMER_ILIC_SOURCE_DIR=${ILIC_SOURCE_DIR}"
                "-DILI2DB_CONSUMER_IOX_SOURCE_DIR=${IOX_SOURCE_DIR}"
                "-DILI2DB_GENERATOR=${CMAKE_GENERATOR}"
                "-DILI2DB_GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
                "-DILI2DB_GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
                "-DILI2DB_BUILD_CONFIG=$<CONFIG>"
                "-DILI2DB_CONSUMER_EXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
                -P "${PROJECT_SOURCE_DIR}/cmake/run_consumer_test.cmake"
        )
        set_tests_properties(ili2db_installed_package_consumer PROPERTIES
            LABELS "packaging"
        )
        set(_ili2db_consumer_env "")
        if(ILI2DB_ENABLE_POSTGRES)
            # The installed ili2dbConfig.cmake calls find_dependency(PostgreSQL);
            # forward the libpq hints to the consumer configuration.
            set(_ili2db_consumer_env
                "ILI2DB_CONSUMER_POSTGRESQL_ROOT=${ILI2DB_POSTGRESQL_ROOT}\;ILI2DB_CONSUMER_POSTGRESQL_EXECUTABLE=${PostgreSQL_EXECUTABLE}")
        endif()
        if(ILI2DB_ENABLE_GPKG)
            if(NOT _ili2db_consumer_env STREQUAL "")
                set(_ili2db_consumer_env
                    "${_ili2db_consumer_env}\;")
            endif()
            set(_ili2db_consumer_env
                "${_ili2db_consumer_env}ILI2DB_CONSUMER_SQLITE3_ROOT=${SQLite3_ROOT}")
        endif()
        set_tests_properties(ili2db_installed_package_consumer PROPERTIES
            ENVIRONMENT "${_ili2db_consumer_env}")
    endif()
endfunction()
