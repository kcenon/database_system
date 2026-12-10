##################################################
# Database System: external and ecosystem dependencies
#
# Resolves required and optional dependencies in this order:
#   1. FindSystemDependency helper module
#   2. Threads (REQUIRED)
#   3. OpenSSL (gated by USE_OPENSSL)
#   4. common_system (REQUIRED, Tier 0)
#   5. thread_system / monitoring_system / container_system (optional)
##################################################

include(FindSystemDependency)

# Find required packages
find_package(Threads REQUIRED)

# OpenSSL for real cryptography in secure_connection (enabled by default, see USE_OPENSSL).
# Rationale: ISO/IEC 27001 A.10 / A.13 recommend authenticated encryption for data in transit
# and keyed hash functions for credential storage. See docs/compliance/ISO_27001.md.
if(USE_OPENSSL)
    find_package(OpenSSL QUIET)
    if(OPENSSL_FOUND)
        message(STATUS "OpenSSL ${OPENSSL_VERSION} found — secure_connection will use PBKDF2/AES-256-GCM")
    else()
        message(WARNING
            "USE_OPENSSL=ON but OpenSSL was not found.\n"
            "  secure_connection will fall back to placeholder crypto (NOT for production).\n"
            "  Install OpenSSL >= 3.0 (vcpkg: 'vcpkg install openssl') or pass -DUSE_OPENSSL=OFF\n"
            "  to acknowledge the insecure build explicitly.")
    endif()
else()
    message(WARNING
        "USE_OPENSSL=OFF — secure_connection will use placeholder crypto only.\n"
        "  This is INSECURE and must not be used for production deployments.\n"
        "  See docs/compliance/ISO_27001.md for the controls this opt-out disables.")
endif()

# common_system integration (REQUIRED for Result<T> pattern)
message(STATUS "Searching for common_system...")
find_system_dependency(common_system)

# Fallback: check for TARGET directly (unified build case where PARENT_SCOPE may not propagate)
if(NOT common_system_FOUND AND TARGET common_system)
    message(STATUS "Found common_system as existing target (unified build)")
    set(common_system_FOUND TRUE)
endif()

if(common_system_FOUND)
    message(STATUS "common_system integration enabled")
    set(BUILD_WITH_COMMON_SYSTEM ON)
else()
    message(FATAL_ERROR "common_system not found! database_system requires common_system v1.0+.\n"
                        "The Result<T> pattern from common_system is now mandatory.\n"
                        "Please install common_system first (Tier 0 dependency).")
endif()

# thread_system integration (optional)
if(USE_THREAD_SYSTEM)
    message(STATUS "Searching for thread_system...")
    find_system_dependency(thread_system)

    if(thread_system_FOUND)
        message(STATUS "thread_system integration enabled")
    else()
        message(WARNING "thread_system not found - integration disabled. Install thread_system or set USE_THREAD_SYSTEM=OFF to suppress this warning.")
        set(USE_THREAD_SYSTEM OFF CACHE BOOL "thread_system not found" FORCE)
    endif()
endif()

# monitoring_system integration (optional)
if(USE_MONITORING_SYSTEM)
    message(STATUS "Searching for monitoring_system...")
    find_system_dependency(monitoring_system)

    if(monitoring_system_FOUND)
        message(STATUS "monitoring_system integration enabled")
    else()
        message(WARNING "monitoring_system not found - integration disabled. Install monitoring_system or set USE_MONITORING_SYSTEM=OFF to suppress this warning.")
        set(USE_MONITORING_SYSTEM OFF CACHE BOOL "monitoring_system not found" FORCE)
    endif()
endif()

# container_system integration (optional)
if(USE_CONTAINER_SYSTEM)
    message(STATUS "Searching for container_system...")
    find_system_dependency(container_system)

    if(container_system_FOUND)
        message(STATUS "container_system integration enabled")
    else()
        message(WARNING "container_system not found - integration disabled. Install container_system or set USE_CONTAINER_SYSTEM=OFF to suppress this warning.")
        set(USE_CONTAINER_SYSTEM OFF CACHE BOOL "container_system not found" FORCE)
    endif()
endif()
