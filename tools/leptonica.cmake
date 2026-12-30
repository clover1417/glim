# Glim passes pixels to Tesseract, so the portable runtime needs no image file
# codecs. In particular, the system TIFF library can pull in GPL-only JBIG-KIT.
cmake_minimum_required(VERSION 3.22)
set(version 1.87.0)
get_filename_component(build "${CMAKE_ARGV3}" ABSOLUTE)
set(prefix "${build}/glim-lept")
set(source "${prefix}/leptonica-${version}")
set(url "https://codeload.github.com/DanBloomberg/leptonica/tar.gz/refs/tags/${version}")
file(DOWNLOAD "${url}"
    "${source}.tar.gz" TLS_VERIFY ON
    EXPECTED_HASH SHA256=fa2b40c5caea96d1bb93a97486262aed8731b69ce25a84a6bf5d25323e33f631)
file(ARCHIVE_EXTRACT INPUT "${source}.tar.gz" DESTINATION "${prefix}")
file(STRINGS "${build}/CMakeCache.txt" flags REGEX "^CMAKE_(C_FLAGS|OSX_DEPLOYMENT_TARGET):STRING=")
list(TRANSFORM flags PREPEND "-D")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${prefix}/build" -G Ninja
    ${flags} -DCMAKE_LIBRARY_OUTPUT_DIRECTORY=${prefix}/lib -DBUILD_SHARED_LIBS=ON -DSW_BUILD=OFF
    -DENABLE_TIFF=OFF -DENABLE_GIF=OFF -DENABLE_WEBP=OFF -DENABLE_OPENJPEG=OFF
    -DENABLE_JPEG=OFF -DENABLE_PNG=OFF -DENABLE_ZLIB=OFF
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${prefix}/build" COMMAND_ERROR_IS_FATAL ANY)
if(CMAKE_HOST_WIN32)
    # MSYS2 Tesseract imports the ABI version, upstream uses the release version.
    file(MAKE_DIRECTORY "${prefix}/bin")
    file(GLOB dll "${prefix}/build/bin/libleptonica*.dll")
    file(COPY_FILE "${dll}" "${prefix}/bin/libleptonica-6.dll" ONLY_IF_DIFFERENT)
endif()
file(COPY "${source}/leptonica-license.txt" DESTINATION "${prefix}/share/licenses/leptonica")
file(WRITE "${prefix}/source.json"
    "{\"name\":\"leptonica\",\"version\":\"${version}\",\"source\":\"${url}\"}\n")
