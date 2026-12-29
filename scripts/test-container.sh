#!/usr/bin/env sh
set -eu

cd /workspace

# Require every optional adapter rather than silently running a partial suite.
cmake -S . -B build \
    -Dvalijson_BUILD_TESTS=ON \
    -Dvalijson_REQUIRE_ALL_ADAPTER_TESTS=ON \
    -Dvalijson_EXCLUDE_BOOST=OFF \
    -Dvalijson_EXCLUDE_JSON11=OFF

# Build and run main test suite.
./scripts/test.sh

# This separate executable overrides RAPIDJSON_DEFAULT_ALLOCATOR with CrtAllocator
# to check adapter type compatibility without mixing RapidJSON configurations
# in the main test suite.
./build/test_rapidjson_crt_allocator
