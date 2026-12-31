# Decoder subset of the pinned DjVuLibre sources. Generate the two small
# adaptations in the build tree, leaving the distributed originals intact.
set(upstream "${PROJECT_SOURCE_DIR}/third_party/djvulibre")
set(units Arrays atomic BSByteStream BSEncodeByteStream ByteStream DataPool debug
    DjVmDir DjVmDir0 DjVmDoc DjVmNav DjVuAnno DjVuDocument DjVuErrorList
    DjVuFileCache DjVuGlobal DjVuGlobalMemory DjVuImage DjVuInfo DjVuMessage
    DjVuMessageLite DjVuNavDir DjVuPalette DjVuPort DjVuText GBitmap GContainer
    GException GIFFManager GMapAreas GOS GPixmap GRect GScaler GSmartPointer
    GString GThreads GUnicode GURL IFFByteStream IW44EncodeCodec IW44Image
    JB2Image MMRDecoder MMX UnicodeByteStream XMLTags ZPCodec)
list(TRANSFORM units PREPEND "${upstream}/")
list(TRANSFORM units APPEND ".cpp")

function(adapt unit from to)
    set(file "${upstream}/${unit}.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    file(READ "${file}" original)
    string(REPLACE "${from}" "${to}" adapted "${original}")
    if(adapted STREQUAL original)
        message(FATAL_ERROR "Unexpected DjVuLibre source: ${unit}")
    endif()
    if(unit STREQUAL "JPEGDecoder")
        string(PREPEND adapted "#include <cstdlib>\n#include <stdexcept>\n")
        string(REPLACE "#include <jerror.h>" "#include <jerror.h>\ntypedef void *backing_store_ptr;\n#include \"jmemcust.h\"" adapted "${adapted}")
    endif()
    file(CONFIGURE OUTPUT "${unit}.cpp" CONTENT "${adapted}" @ONLY)
endfunction()

# Only self-contained pages are passed in. The existing worker owns the
# timeout and cancellation; no new thread is needed or permitted. Retain
# the same reference as static_decode_func: get_count()==1 means cancelled.
adapt(DjVuFile "decode_thread=new GThread();\n      decode_thread->create(static_decode_func, this);"
    "GP<DjVuFile> running = decode_life_saver;\n      decode_life_saver=0;\n      decode_func();")
# Keep the bounded ByteStream source. Replace only the PPM-based raster conversion.
file(READ "${upstream}/JPEGDecoder.cpp" jpeg)
string(FIND "${jpeg}" "  struct jpeg_decompress_struct cinfo;" begin)
set(last_line "  pix.init(outputBlock);")
string(FIND "${jpeg}" "${last_line}" finish)
if(begin LESS 0 OR finish LESS begin)
    message(FATAL_ERROR "Unexpected DjVuLibre JPEGDecoder")
endif()
string(LENGTH "${last_line}" last_length)
math(EXPR length "${finish} - ${begin} + ${last_length}")
string(SUBSTRING "${jpeg}" ${begin} ${length} conversion)
adapt(JPEGDecoder "${conversion}" "#include \"jpeg_memory.inc\"")

add_library(vove-djvulibre STATIC ${units}
    "${CMAKE_CURRENT_BINARY_DIR}/DjVuFile.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/JPEGDecoder.cpp")
target_include_directories(vove-djvulibre SYSTEM PUBLIC "${upstream}")
target_include_directories(vove-djvulibre PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${VOVE_MUPDF_SOURCE_ROOT}/scripts/libjpeg"
    "${VOVE_MUPDF_SOURCE_ROOT}/thirdparty/libjpeg"
    "${VOVE_MUPDF_SOURCE_ROOT}/source/fitz")
target_compile_definitions(vove-djvulibre PUBLIC DJVUAPI= HAVE_NAMESPACES=1
    HAVE_STDINCLUDES=1 HAVE_STDINT_H=1 HAVE_WCHAR_T=1 HAVE_BOOL=1
    HAVE_MEMBER_TEMPLATES=1 HAVE_TYPENAME=1 HAS_WCHAR=1 HAS_MBSTATE=1
    HAS_WCTYPE=1 HAS_CTRL_C_IN_ERR_MSG=1 NEED_JPEG_DECODER=1 HAVE_JPEG=1
    HAVE_SNPRINTF=1 HAVE_INTEL_ATOMIC_BUILTINS=1)
if(UNIX)
    target_compile_definitions(vove-djvulibre PUBLIC UNIX=1 HAVE_PTHREAD=1
        HAVE_UNISTD_H=1 HAVE_SYS_TIME_H=1 HAVE_STRERROR=1 HAVE_SCHED_YIELD=1)
    target_link_libraries(vove-djvulibre PUBLIC Threads::Threads)
endif()
if(APPLE)
    target_link_libraries(vove-djvulibre PRIVATE "-framework CoreFoundation")
endif()
# Some retained library objects still reference encode methods. Leave those
# definitions available for the linker, discard unused sections at link time.
set_source_files_properties("${upstream}/DjVuPalette.cpp" "${upstream}/DjVmDir0.cpp"
    "${upstream}/DjVuNavDir.cpp" "${CMAKE_CURRENT_BINARY_DIR}/DjVuFile.cpp"
    PROPERTIES COMPILE_DEFINITIONS NEED_DECODER_ONLY=1)
target_compile_features(vove-djvulibre PRIVATE cxx_std_17)
target_compile_options(vove-djvulibre PRIVATE -Os -w -ffunction-sections -fdata-sections)
target_link_libraries(vove-djvulibre PRIVATE vove-mupdf vove-mupdf-third)
add_dependencies(vove-djvulibre vove-verify-mupdf-contour)
