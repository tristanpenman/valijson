#!/bin/bash -eu

git submodule update --init --depth 1 thirdparty

mkdir build
cd build
cmake \
  -Dvalijson_BUILD_TESTS=TRUE \
  -Dvalijson_BUILD_EXAMPLES=FALSE \
  -Dvalijson_EXCLUDE_BOOST=TRUE \
  ..

make -j"$(nproc)"

cd ../tests/fuzzing

# CXXFLAGS may contain spaces
# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
    -DVALIJSON_USE_EXCEPTIONS=1 \
	-I/src/valijson/thirdparty/rapidjson/include \
	-I/src/valijson/include \
	fuzzer.cpp -o "${OUT}/fuzzer"

# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
    -DVALIJSON_USE_EXCEPTIONS=1 \
    -DVALIJSON_FUZZ_SIMDJSON \
	-I/src/valijson/thirdparty/simdjson/singleheader \
	-I/src/valijson/include \
	fuzzer.cpp /src/valijson/thirdparty/simdjson/singleheader/simdjson.cpp \
	-o "${OUT}/simdjson_fuzzer"

# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
	-I/src/valijson/include \
	uri_fuzzer.cpp -o "${OUT}/uri_fuzzer"

# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
    -DVALIJSON_USE_EXCEPTIONS=1 \
	-I/src/valijson/thirdparty/rapidjson/include \
	-I/src/valijson/include \
	format_fuzzer.cpp -o "${OUT}/format_fuzzer"
cp format_fuzzer.dict "${OUT}/format_fuzzer.dict"

# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
    -DVALIJSON_USE_EXCEPTIONS=1 \
    -DPICOJSON_USE_INT64 \
	-I/src/valijson/thirdparty/jsoncpp/include \
	-I/src/valijson/thirdparty/nlohmann-json/include \
	-I/src/valijson/thirdparty/picojson \
	-I/src/valijson/thirdparty/rapidjson/include \
	-I/src/valijson/include \
	adapter_fuzzer.cpp \
	/src/valijson/thirdparty/jsoncpp/src/lib_json/json_reader.cpp \
	/src/valijson/thirdparty/jsoncpp/src/lib_json/json_value.cpp \
	/src/valijson/thirdparty/jsoncpp/src/lib_json/json_writer.cpp \
	-o "${OUT}/adapter_fuzzer"

# shellcheck disable=SC2086
"$CXX" $CXXFLAGS "$LIB_FUZZING_ENGINE" \
    -DVALIJSON_USE_EXCEPTIONS=1 \
	-I/src/valijson/thirdparty/rapidjson/include \
	-I/src/valijson/include \
	reference_fuzzer.cpp -o "${OUT}/reference_fuzzer"

cp json_schema.dict "${OUT}/fuzzer.dict"
cp json_schema.dict "${OUT}/simdjson_fuzzer.dict"

mkdir seed_corpus

find "${SRC}/valijson/thirdparty/JSON-Schema-Test-Suite/validation/tests" -name "*.json" | while read file; do
    sha1=$(sha1sum "$file" | awk '{print $1}')
    cp "$file" seed_corpus/"${sha1}"
done

zip -j -r "${OUT}/fuzzer_seed_corpus.zip" seed_corpus
cp "${OUT}/fuzzer_seed_corpus.zip" "${OUT}/simdjson_fuzzer_seed_corpus.zip"
cp "${OUT}/fuzzer_seed_corpus.zip" "${OUT}/adapter_fuzzer_seed_corpus.zip"

# Each seed for the URI fuzzer is a base URI and a reference, separated by a
# newline: the examples from RFC 3986, section 5.4
mkdir uri_seed_corpus
for reference in g:h g ./g g/ /g //g '?y' 'g?y' '#s' 'g#s' 'g?y#s' ';x' 'g;x' \
        'g;x?y#s' '' . ./ .. ../ ../g ../.. ../../ ../../g ../../../g /./g \
        /../g g. .g g.. ..g ./../g ./g/. g/./h g/../h 'g;x=1/./y' \
        'g;x=1/../y' 'g?y/./x' 'g?y/../x' 'g#s/./x' 'g#s/../x' http:g; do
    printf 'http://a/b/c/d;p?q\n%s' "$reference" > uri_seed_corpus/"$(printf '%s' "$reference" | sha1sum | awk '{print $1}')"
done
zip -j -r "${OUT}/uri_fuzzer_seed_corpus.zip" uri_seed_corpus
