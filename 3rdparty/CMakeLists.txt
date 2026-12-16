if (CMAKE_CROSSCOMPILING)
  set(OPENRBX_HOST_COMPILER_OPTIONS)
  set(OPENRBX_TARGET_COMPILER_OPTIONS -DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE})
else()
  set(OPENRBX_HOST_COMPILER_OPTIONS -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER})
  set(OPENRBX_TARGET_COMPILER_OPTIONS -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER})
endif()
if (EMSCRIPTEN)
  list(APPEND OPENRBX_TARGET_COMPILER_OPTIONS -DCMAKE_C_FLAGS=-pthread)
endif()

if (NOT EMSCRIPTEN)
  set(OPENRBX_QTBASE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/qtbase")
  set(OPENRBX_QTBASE_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/qtbase-build")
  set(OPENRBX_QTBASE_PREFIX "${OPENRBX_QTBASE_BINARY_DIR}/install")

  set(OPENRBX_QTBASE_OPTIONS
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_INSTALL_PREFIX=${OPENRBX_QTBASE_PREFIX}
    -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
    -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
    -DBUILD_SHARED_LIBS=ON
    -DQT_BUILD_TESTS=OFF
    -DQT_BUILD_EXAMPLES=OFF
    -DFEATURE_sql=OFF
    -DFEATURE_network=OFF
    -DFEATURE_testlib=OFF
    -DFEATURE_concurrent=OFF
    -DFEATURE_dbus=OFF
    -DFEATURE_vulkan=OFF
    -DINPUT_opengl=no
    -DFEATURE_xml=OFF
    -DQT_GENERATE_SBOM=OFF
  )
  if (WIN32)
    list(APPEND OPENRBX_QTBASE_OPTIONS -DFEATURE_windeployqt=OFF -DFEATURE_printsupport=OFF)
  else()
    list(APPEND OPENRBX_QTBASE_OPTIONS
      -DFEATURE_printsupport=ON
      -DFEATURE_cups=ON
      -DFEATURE_icu=OFF
      -DFEATURE_glib=ON
      -DFEATURE_libudev=OFF
      -DFEATURE_evdev=OFF
      -DFEATURE_eglfs=OFF
      -DFEATURE_linuxfb=OFF
      -DFEATURE_vnc=OFF
      -DFEATURE_xcb=ON
      -DFEATURE_system_zlib=OFF
      -DFEATURE_system_png=OFF
      -DFEATURE_system_jpeg=OFF
      -DFEATURE_system_pcre2=OFF
      -DFEATURE_system_harfbuzz=OFF
      -DFEATURE_system_doubleconversion=OFF
      -DFEATURE_system_libb2=OFF
    )
  endif()

  if (NOT EXISTS "${OPENRBX_QTBASE_PREFIX}/lib/cmake/Qt6/Qt6Config.cmake")
    message(STATUS "Building qtbase in ${OPENRBX_QTBASE_BINARY_DIR}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -S "${OPENRBX_QTBASE_SOURCE_DIR}" -B "${OPENRBX_QTBASE_BINARY_DIR}" -G Ninja
              ${OPENRBX_QTBASE_OPTIONS}
      RESULT_VARIABLE result
    )
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qtbase configure failed")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_QTBASE_BINARY_DIR}" RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qtbase build failed")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${OPENRBX_QTBASE_BINARY_DIR}" RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qtbase install failed")
    endif()
  endif()

  if (NOT EXISTS "${OPENRBX_QTBASE_PREFIX}/lib/cmake/Qt6Core5Compat/Qt6Core5CompatConfig.cmake")
    set(OPENRBX_QT5COMPAT_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/qt5compat-build")
    message(STATUS "Building qt5compat in ${OPENRBX_QT5COMPAT_BINARY_DIR}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/qt5compat" -B "${OPENRBX_QT5COMPAT_BINARY_DIR}" -G Ninja
              -DCMAKE_BUILD_TYPE=Release
              -DCMAKE_PREFIX_PATH=${OPENRBX_QTBASE_PREFIX}
              -DCMAKE_INSTALL_PREFIX=${OPENRBX_QTBASE_PREFIX}
              -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
              -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
              -DQT_BUILD_TESTS=OFF
              -DQT_BUILD_EXAMPLES=OFF
              -DQT_GENERATE_SBOM=OFF
      RESULT_VARIABLE result
    )
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qt5compat configure failed")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_QT5COMPAT_BINARY_DIR}" RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qt5compat build failed")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${OPENRBX_QT5COMPAT_BINARY_DIR}" RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "qt5compat install failed")
    endif()
  endif()

  list(APPEND CMAKE_PREFIX_PATH "${OPENRBX_QTBASE_PREFIX}")
  set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
endif()

foreach(option SDL_SHARED SDL_TEST_LIBRARY SDL_TESTS SDL_EXAMPLES SDL_INSTALL SDL_UNINSTALL
               SDL_AUDIO SDL_GPU SDL_RENDER SDL_CAMERA SDL_JOYSTICK SDL_HAPTIC SDL_HIDAPI SDL_POWER SDL_SENSOR
               SDL_DIALOG SDL_TRAY SDL_WAYLAND SDL_KMSDRM SDL_OPENGLES SDL_OFFSCREEN SDL_PIPEWIRE
               SDL_LIBUDEV SDL_DBUS SDL_IBUS SDL_LIBURING SDL_FRIBIDI SDL_LIBTHAI)
  set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL_STATIC ON CACHE BOOL "" FORCE)
if (EMSCRIPTEN)
  set(SDL_AUDIO ON CACHE BOOL "" FORCE)
  set(SDL_PTHREADS ON CACHE BOOL "" FORCE)
else()
  set(SDL_VULKAN ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(SDL3 EXCLUDE_FROM_ALL)

foreach(option ALSOFT_UTILS ALSOFT_EXAMPLES ALSOFT_INSTALL ALSOFT_INSTALL_CONFIG ALSOFT_INSTALL_HRTF_DATA
               ALSOFT_INSTALL_AMBDEC_PRESETS ALSOFT_INSTALL_EXAMPLES ALSOFT_INSTALL_UTILS ALSOFT_UPDATE_BUILD_VERSION)
  set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
if (EMSCRIPTEN)
  file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/SDL3Config.cmake" "")
  set(LIBTYPE STATIC)
  set(HAVE_WFUNCTION_EFFECTS OFF CACHE INTERNAL "")
  foreach(flag HAVE_WL_Z_NOEXECSTACK HAVE_WL_Z_RELRO HAVE_WL_Z_NOW)
    set(${flag} OFF CACHE INTERNAL "")
  endforeach()
  foreach(option ALSOFT_ENABLE_MODULES ALSOFT_CPUEXT_NEON ALSOFT_BACKEND_PIPEWIRE ALSOFT_BACKEND_PULSEAUDIO
                 ALSOFT_BACKEND_ALSA ALSOFT_BACKEND_WAVE)
    set(${option} OFF CACHE BOOL "" FORCE)
  endforeach()
  foreach(option ALSOFT_BACKEND_SDL3 ALSOFT_REQUIRE_SDL3)
    set(${option} ON CACHE BOOL "" FORCE)
  endforeach()
elseif (NOT WIN32)
  foreach(option ALSOFT_BACKEND_OSS ALSOFT_BACKEND_JACK ALSOFT_BACKEND_PORTAUDIO ALSOFT_BACKEND_SNDIO
                 ALSOFT_BACKEND_SOLARIS)
    set(${option} OFF CACHE BOOL "" FORCE)
  endforeach()
  foreach(option ALSOFT_REQUIRE_PIPEWIRE ALSOFT_REQUIRE_PULSEAUDIO ALSOFT_REQUIRE_ALSA)
    set(${option} ON CACHE BOOL "" FORCE)
  endforeach()
endif()
add_subdirectory(openal-soft EXCLUDE_FROM_ALL)
set_target_properties(OpenAL PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
  LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)

set(LIBOPENMPT "${CMAKE_CURRENT_SOURCE_DIR}/libopenmpt")
file(GLOB OPENRBX_LIBOPENMPT_SOURCES
  "${LIBOPENMPT}/src/openmpt/all/*.cpp"
  "${LIBOPENMPT}/src/openmpt/base/*.cpp"
  "${LIBOPENMPT}/src/openmpt/logging/*.cpp"
  "${LIBOPENMPT}/src/openmpt/random/*.cpp"
  "${LIBOPENMPT}/src/openmpt/fileformat_base/*.cpp"
  "${LIBOPENMPT}/src/openmpt/soundbase/*.cpp"
  "${LIBOPENMPT}/src/openmpt/soundfile_data/*.cpp"
  "${LIBOPENMPT}/common/*.cpp"
  "${LIBOPENMPT}/soundlib/*.cpp"
  "${LIBOPENMPT}/soundlib/plugins/*.cpp"
  "${LIBOPENMPT}/soundlib/plugins/dmo/*.cpp"
  "${LIBOPENMPT}/sounddsp/*.cpp"
  "${LIBOPENMPT}/libopenmpt/*.cpp"
)
add_library(openmpt STATIC ${OPENRBX_LIBOPENMPT_SOURCES})
target_include_directories(openmpt PRIVATE "${LIBOPENMPT}/src" "${LIBOPENMPT}/common")
target_include_directories(openmpt PUBLIC "${LIBOPENMPT}")
target_compile_definitions(openmpt PRIVATE LIBOPENMPT_BUILD)
set_target_properties(openmpt PROPERTIES CXX_STANDARD 20)

add_library(stb_vorbis STATIC stb/stb_vorbis.c)
target_include_directories(stb_vorbis PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/stb")
target_compile_definitions(stb_vorbis PUBLIC STB_VORBIS_NO_STDIO STB_VORBIS_NO_PUSHDATA_API)

add_subdirectory(enet EXCLUDE_FROM_ALL)
target_include_directories(enet PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/enet/include")

set(CPUINFO_LIBRARY_TYPE static CACHE STRING "" FORCE)
foreach(option CPUINFO_BUILD_TOOLS CPUINFO_BUILD_UNIT_TESTS CPUINFO_BUILD_MOCK_TESTS CPUINFO_BUILD_BENCHMARKS
               CPUINFO_BUILD_PKG_CONFIG)
  set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory(cpuinfo EXCLUDE_FROM_ALL)

set(LUAU "${CMAKE_CURRENT_SOURCE_DIR}/luau")
file(GLOB OPENRBX_LUAU_SOURCES
  "${LUAU}/Common/src/*.cpp"
  "${LUAU}/Ast/src/*.cpp"
  "${LUAU}/Bytecode/src/*.cpp"
  "${LUAU}/Compiler/src/*.cpp"
  "${LUAU}/VM/src/*.cpp"
)
add_library(luau STATIC ${OPENRBX_LUAU_SOURCES})
target_include_directories(luau PUBLIC
  "${LUAU}/Common/include"
  "${LUAU}/Ast/include"
  "${LUAU}/Bytecode/include"
  "${LUAU}/Compiler/include"
  "${LUAU}/VM/include"
)
target_include_directories(luau PRIVATE "${LUAU}/VM/src")
set_target_properties(luau PROPERTIES CXX_STANDARD 17 CXX_CLANG_TIDY "")
if (MSVC)
  target_compile_options(luau PRIVATE /O2 /EHsc)
  target_compile_definitions(luau PRIVATE _CRT_SECURE_NO_WARNINGS)
  set_source_files_properties("${LUAU}/VM/src/lvmexecute.cpp" PROPERTIES COMPILE_OPTIONS /d2ssa-pre-)
else()
  target_compile_options(luau PRIVATE -fno-math-errno)
endif()

if (MSVC)
  set(CMAKE_CXX_FLAGS "/nologo")
  set(CMAKE_C_FLAGS "/nologo")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "")
  set(CMAKE_C_FLAGS_RELWITHDEBINFO "")
  set(CMAKE_CXX_FLAGS_RELEASE "")
  set(CMAKE_C_FLAGS_RELEASE "")
endif()

set(ZLIB "${CMAKE_CURRENT_SOURCE_DIR}/zlib")
set(LIBPNG "${CMAKE_CURRENT_SOURCE_DIR}/qtbase/src/3rdparty/libpng")
set(LIBJPEG "${CMAKE_CURRENT_SOURCE_DIR}/qtbase/src/3rdparty/libjpeg/src")
set(LIBTIFF "${CMAKE_CURRENT_SOURCE_DIR}/libtiff")

file(GLOB OPENRBX_ZLIB_SOURCES "${ZLIB}/*.c")
file(GLOB OPENRBX_LIBTIFF_SOURCES "${LIBTIFF}/*.c")
set(OPENRBX_LIBPNG_SOURCES
  "${LIBPNG}/png.c"
  "${LIBPNG}/pngerror.c"
  "${LIBPNG}/pngget.c"
  "${LIBPNG}/pngmem.c"
  "${LIBPNG}/pngpread.c"
  "${LIBPNG}/pngread.c"
  "${LIBPNG}/pngrio.c"
  "${LIBPNG}/pngrtran.c"
  "${LIBPNG}/pngrutil.c"
  "${LIBPNG}/pngset.c"
  "${LIBPNG}/pngtrans.c"
  "${LIBPNG}/pngwio.c"
  "${LIBPNG}/pngwrite.c"
  "${LIBPNG}/pngwtran.c"
  "${LIBPNG}/pngwutil.c"
)
set(OPENRBX_LIBJPEG16_SOURCES
  "${LIBJPEG}/jcapistd.c"
  "${LIBJPEG}/jccolor.c"
  "${LIBJPEG}/jcdiffct.c"
  "${LIBJPEG}/jclossls.c"
  "${LIBJPEG}/jcmainct.c"
  "${LIBJPEG}/jcprepct.c"
  "${LIBJPEG}/jcsample.c"
  "${LIBJPEG}/jdapistd.c"
  "${LIBJPEG}/jdcolor.c"
  "${LIBJPEG}/jddiffct.c"
  "${LIBJPEG}/jdlossls.c"
  "${LIBJPEG}/jdmainct.c"
  "${LIBJPEG}/jdpostct.c"
  "${LIBJPEG}/jdsample.c"
  "${LIBJPEG}/jutils.c"
)
set(OPENRBX_LIBJPEG12_SOURCES
  ${OPENRBX_LIBJPEG16_SOURCES}
  "${LIBJPEG}/jccoefct.c"
  "${LIBJPEG}/jcdctmgr.c"
  "${LIBJPEG}/jdcoefct.c"
  "${LIBJPEG}/jddctmgr.c"
  "${LIBJPEG}/jdmerge.c"
  "${LIBJPEG}/jfdctfst.c"
  "${LIBJPEG}/jfdctint.c"
  "${LIBJPEG}/jidctflt.c"
  "${LIBJPEG}/jidctfst.c"
  "${LIBJPEG}/jidctint.c"
  "${LIBJPEG}/jidctred.c"
  "${LIBJPEG}/jquant1.c"
  "${LIBJPEG}/jquant2.c"
)
set(OPENRBX_LIBJPEG_SOURCES
  ${OPENRBX_LIBJPEG12_SOURCES}
  "${LIBJPEG}/jaricom.c"
  "${LIBJPEG}/jcapimin.c"
  "${LIBJPEG}/jcarith.c"
  "${LIBJPEG}/jchuff.c"
  "${LIBJPEG}/jcicc.c"
  "${LIBJPEG}/jcinit.c"
  "${LIBJPEG}/jclhuff.c"
  "${LIBJPEG}/jcmarker.c"
  "${LIBJPEG}/jcmaster.c"
  "${LIBJPEG}/jcomapi.c"
  "${LIBJPEG}/jcparam.c"
  "${LIBJPEG}/jcphuff.c"
  "${LIBJPEG}/jctrans.c"
  "${LIBJPEG}/jdapimin.c"
  "${LIBJPEG}/jdarith.c"
  "${LIBJPEG}/jdatadst.c"
  "${LIBJPEG}/jdatasrc.c"
  "${LIBJPEG}/jdhuff.c"
  "${LIBJPEG}/jdicc.c"
  "${LIBJPEG}/jdinput.c"
  "${LIBJPEG}/jdlhuff.c"
  "${LIBJPEG}/jdmarker.c"
  "${LIBJPEG}/jdmaster.c"
  "${LIBJPEG}/jdphuff.c"
  "${LIBJPEG}/jdtrans.c"
  "${LIBJPEG}/jerror.c"
  "${LIBJPEG}/jfdctflt.c"
  "${LIBJPEG}/jmemmgr.c"
  "${LIBJPEG}/jmemnobs.c"
  "${LIBJPEG}/jpeg_nbits.c"
)

add_library(zlib STATIC ${OPENRBX_ZLIB_SOURCES})
target_include_directories(zlib PUBLIC "${ZLIB}")
if (NOT WIN32)
  target_compile_definitions(zlib PUBLIC HAVE_UNISTD_H)
endif()

add_library(libpng STATIC ${OPENRBX_LIBPNG_SOURCES})
target_include_directories(libpng PUBLIC "${LIBPNG}")
target_compile_definitions(libpng PRIVATE PNG_ARM_NEON_OPT=0 PNG_POWERPC_VSX_OPT=0 PUBLIC PNG_IMPEXP=)
target_link_libraries(libpng PUBLIC zlib)

add_library(libjpeg12 OBJECT ${OPENRBX_LIBJPEG12_SOURCES})
add_library(libjpeg16 OBJECT ${OPENRBX_LIBJPEG16_SOURCES})
target_compile_definitions(libjpeg12 PRIVATE BITS_IN_JSAMPLE=12)
target_compile_definitions(libjpeg16 PRIVATE BITS_IN_JSAMPLE=16)
add_library(libjpeg STATIC ${OPENRBX_LIBJPEG_SOURCES} $<TARGET_OBJECTS:libjpeg12> $<TARGET_OBJECTS:libjpeg16>)
target_include_directories(libjpeg PUBLIC "${LIBJPEG}")

set(TIFF_INT8_T int8_t)
set(TIFF_INT16_T int16_t)
set(TIFF_INT32_T int32_t)
set(TIFF_INT64_T int64_t)
set(TIFF_UINT8_T uint8_t)
set(TIFF_UINT16_T uint16_t)
set(TIFF_UINT32_T uint32_t)
set(TIFF_UINT64_T uint64_t)
if (CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(TIFF_SSIZE_T int64_t)
else()
  set(TIFF_SSIZE_T int32_t)
endif()
set(SIZEOF_SIZE_T ${CMAKE_SIZEOF_VOID_P})
set(HOST_BIG_ENDIAN 0)
set(WORDS_BIGENDIAN 0)
set(HAVE_DECL_OPTARG 0)
set(HAVE_IEEEFP 1)
set(HAVE_ASSERT_H 1)
set(HAVE_FCNTL_H 1)
set(HAVE_SYS_TYPES_H 1)
if (WIN32)
  set(HAVE_IO_H 1)
else()
  set(HAVE_UNISTD_H 1)
  set(HAVE_STRINGS_H 1)
endif()
set(CCITT_SUPPORT 1)
set(JPEG_SUPPORT 1)
set(LOGLUV_SUPPORT 1)
set(LZW_SUPPORT 1)
set(NEXT_SUPPORT 1)
set(PACKBITS_SUPPORT 1)
set(PIXARLOG_SUPPORT 1)
set(THUNDER_SUPPORT 1)
set(ZIP_SUPPORT 1)
set(STRIPCHOP_DEFAULT 1)
set(SUBIFD_SUPPORT 1)
set(DEFAULT_EXTRASAMPLE_AS_ALPHA 1)
set(CHECK_JPEG_YCBCR_SUBSAMPLING 1)
set(TIFF_MAX_DIR_COUNT 1048576)
set(PACKAGE_NAME "LibTIFF Software")
set(PACKAGE_TARNAME tiff)
set(PACKAGE_BUGREPORT "tiff@lists.osgeo.org")
configure_file("${LIBTIFF}/tiffconf.h.cmake.in" "${CMAKE_CURRENT_BINARY_DIR}/libtiff/tiffconf.h")
configure_file("${LIBTIFF}/tif_config.h.cmake.in" "${CMAKE_CURRENT_BINARY_DIR}/libtiff/tif_config.h")
add_library(libtiff STATIC ${OPENRBX_LIBTIFF_SOURCES})
target_include_directories(libtiff PUBLIC "${LIBTIFF}" "${CMAKE_CURRENT_BINARY_DIR}/libtiff")
target_link_libraries(libtiff PRIVATE zlib libjpeg)

foreach(name zlib libpng libjpeg12 libjpeg16 libjpeg libtiff)
  set_target_properties(${name} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  if (MSVC)
    target_compile_definitions(${name} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${name} PRIVATE /O2)
  else()
    target_compile_options(${name} PRIVATE -fexceptions)
  endif()
endforeach()

set(G3D "${PROJECT_SOURCE_DIR}/Client/Rendering/g3d")

file(GLOB OPENRBX_GRAPHICS3D_SOURCES "${G3D}/g3dcpp/*.cpp")

add_library(graphics3d STATIC ${OPENRBX_GRAPHICS3D_SOURCES})
add_library(glg3d_lighting STATIC "${G3D}/glg3dcpp/LightingParameters.cpp")
set(OPENRBX_G3D_TARGETS graphics3d glg3d_lighting)

target_link_libraries(graphics3d PRIVATE zlib libpng libjpeg)

foreach(name ${OPENRBX_G3D_TARGETS})
  target_include_directories(${name} PRIVATE "${G3D}/include")
  if (WIN32)
    target_compile_definitions(${name} PRIVATE WIN32 NDEBUG _LIB G3D_BUILDING_LIBRARY_DLL _VC80_UPGRADE=0x0710 _MBCS)
  else()
    target_compile_definitions(${name} PRIVATE NDEBUG _LIB G3D_DEBUG_NOGUI)
    set_target_properties(${name} PROPERTIES C_STANDARD 99)
  endif()
  if (MSVC)
    target_compile_options(${name} PRIVATE /O2 /Ob1 /GF /EHsc /Gy)
  endif()
endforeach()
if (MSVC)
  target_compile_options(graphics3d PRIVATE /W2 /EHc-)
  target_compile_options(glg3d_lighting PRIVATE /W3)
endif()

foreach(name graphics3d glg3d_lighting)
  if (TARGET ${name})
    set_target_properties(${name} PROPERTIES
      C_CLANG_TIDY "" CXX_CLANG_TIDY "" CXX_INCLUDE_WHAT_YOU_USE "")
  endif()
endforeach()

set(OGRE "${PROJECT_SOURCE_DIR}/3rdparty/ogrenew")

set(OPENRBX_OGREMAIN_SOURCES
  "${OGRE}/OgreMain/src/OgreAlignedAllocator.cpp"
  "${OGRE}/OgreMain/src/OgreAnimable.cpp"
  "${OGRE}/OgreMain/src/OgreAnimation.cpp"
  "${OGRE}/OgreMain/src/OgreAnimationState.cpp"
  "${OGRE}/OgreMain/src/OgreAnimationTrack.cpp"
  "${OGRE}/OgreMain/src/OgreArchiveManager.cpp"
  "${OGRE}/OgreMain/src/OgreAutoParamDataSource.cpp"
  "${OGRE}/OgreMain/src/OgreBillboard.cpp"
  "${OGRE}/OgreMain/src/OgreBillboardChain.cpp"
  "${OGRE}/OgreMain/src/OgreBillboardParticleRenderer.cpp"
  "${OGRE}/OgreMain/src/OgreBillboardSet.cpp"
  "${OGRE}/OgreMain/src/OgreBone.cpp"
  "${OGRE}/OgreMain/src/OgreBorderPanelOverlayElement.cpp"
  "${OGRE}/OgreMain/src/OgreCamera.cpp"
  "${OGRE}/OgreMain/src/OgreCodec.cpp"
  "${OGRE}/OgreMain/src/OgreColourValue.cpp"
  "${OGRE}/OgreMain/src/OgreCommon.cpp"
  "${OGRE}/OgreMain/src/OgreCompiler2Pass.cpp"
  "${OGRE}/OgreMain/src/OgreCompositionPass.cpp"
  "${OGRE}/OgreMain/src/OgreCompositionTargetPass.cpp"
  "${OGRE}/OgreMain/src/OgreCompositionTechnique.cpp"
  "${OGRE}/OgreMain/src/OgreCompositor.cpp"
  "${OGRE}/OgreMain/src/OgreCompositorChain.cpp"
  "${OGRE}/OgreMain/src/OgreCompositorInstance.cpp"
  "${OGRE}/OgreMain/src/OgreCompositorManager.cpp"
  "${OGRE}/OgreMain/src/OgreCompositorScriptCompiler.cpp"
  "${OGRE}/OgreMain/src/OgreCompositorSerializer.cpp"
  "${OGRE}/OgreMain/src/WIN32/OgreConfigDialog.cpp"
  "${OGRE}/OgreMain/src/OgreConfigFile.cpp"
  "${OGRE}/OgreMain/src/OgreControllerManager.cpp"
  "${OGRE}/OgreMain/src/OgreConvexBody.cpp"
  "${OGRE}/OgreMain/src/OgreDataStream.cpp"
  "${OGRE}/OgreMain/src/OgreDDSCodec.cpp"
  "${OGRE}/OgreMain/src/OgreDefaultHardwareBufferManager.cpp"
  "${OGRE}/OgreMain/src/OgreDefaultSceneQueries.cpp"
  "${OGRE}/OgreMain/src/OgreDynLib.cpp"
  "${OGRE}/OgreMain/src/OgreDynLibManager.cpp"
  "${OGRE}/OgreMain/src/OgreEdgeListBuilder.cpp"
  "${OGRE}/OgreMain/src/OgreEntity.cpp"
  "${OGRE}/OgreMain/src/WIN32/OgreErrorDialog.cpp"
  "${OGRE}/OgreMain/src/OgreException.cpp"
  "${OGRE}/OgreMain/src/OgreExternalTextureSource.cpp"
  "${OGRE}/OgreMain/src/OgreExternalTextureSourceManager.cpp"
  "${OGRE}/OgreMain/src/OgreFileSystem.cpp"
  "${OGRE}/OgreMain/src/OgreFont.cpp"
  "${OGRE}/OgreMain/src/OgreFontManager.cpp"
  "${OGRE}/OgreMain/src/OgreFreeImageCodec.cpp"
  "${OGRE}/OgreMain/src/OgreFrustum.cpp"
  "${OGRE}/OgreMain/src/OgreGpuProgram.cpp"
  "${OGRE}/OgreMain/src/OgreGpuProgramManager.cpp"
  "${OGRE}/OgreMain/src/OgreGpuProgramUsage.cpp"
  "${OGRE}/OgreMain/src/OgreHardwareBufferManager.cpp"
  "${OGRE}/OgreMain/src/OgreHardwareIndexBuffer.cpp"
  "${OGRE}/OgreMain/src/OgreHardwareOcclusionQuery.cpp"
  "${OGRE}/OgreMain/src/OgreHardwarePixelBuffer.cpp"
  "${OGRE}/OgreMain/src/OgreHardwareVertexBuffer.cpp"
  "${OGRE}/OgreMain/src/OgreHighLevelGpuProgram.cpp"
  "${OGRE}/OgreMain/src/OgreHighLevelGpuProgramManager.cpp"
  "${OGRE}/OgreMain/src/OgreImage.cpp"
  "${OGRE}/OgreMain/src/OgreInstancedGeometry.cpp"
  "${OGRE}/OgreMain/src/OgreKeyFrame.cpp"
  "${OGRE}/OgreMain/src/OgreLight.cpp"
  "${OGRE}/OgreMain/src/OgreLog.cpp"
  "${OGRE}/OgreMain/src/OgreLogManager.cpp"
  "${OGRE}/OgreMain/src/OgreManualObject.cpp"
  "${OGRE}/OgreMain/src/OgreMaterial.cpp"
  "${OGRE}/OgreMain/src/OgreMaterialManager.cpp"
  "${OGRE}/OgreMain/src/OgreMaterialScriptCompiler.cpp"
  "${OGRE}/OgreMain/src/OgreMaterialSerializer.cpp"
  "${OGRE}/OgreMain/src/OgreMath.cpp"
  "${OGRE}/OgreMain/src/OgreMatrix3.cpp"
  "${OGRE}/OgreMain/src/OgreMatrix4.cpp"
  "${OGRE}/OgreMain/src/OgreMemoryManager.cpp"
  "${OGRE}/OgreMain/src/OgreMesh.cpp"
  "${OGRE}/OgreMain/src/OgreMeshManager.cpp"
  "${OGRE}/OgreMain/src/OgreMeshSerializer.cpp"
  "${OGRE}/OgreMain/src/OgreMeshSerializerImpl.cpp"
  "${OGRE}/OgreMain/src/OgreMovableObject.cpp"
  "${OGRE}/OgreMain/src/OgreMovablePlane.cpp"
  "${OGRE}/OgreMain/src/OgreNode.cpp"
  "${OGRE}/OgreMain/src/OgreNumerics.cpp"
  "${OGRE}/OgreMain/src/OgreOptimisedUtil.cpp"
  "${OGRE}/OgreMain/src/OgreOptimisedUtilGeneral.cpp"
  "${OGRE}/OgreMain/src/OgreOptimisedUtilSSE.cpp"
  "${OGRE}/OgreMain/src/OgreOverlay.cpp"
  "${OGRE}/OgreMain/src/OgreOverlayContainer.cpp"
  "${OGRE}/OgreMain/src/OgreOverlayElement.cpp"
  "${OGRE}/OgreMain/src/OgreOverlayElementCommands.cpp"
  "${OGRE}/OgreMain/src/OgreOverlayManager.cpp"
  "${OGRE}/OgreMain/src/OgrePanelOverlayElement.cpp"
  "${OGRE}/OgreMain/src/OgreParticle.cpp"
  "${OGRE}/OgreMain/src/OgreParticleEmitter.cpp"
  "${OGRE}/OgreMain/src/OgreParticleEmitterCommands.cpp"
  "${OGRE}/OgreMain/src/OgreParticleIterator.cpp"
  "${OGRE}/OgreMain/src/OgreParticleSystem.cpp"
  "${OGRE}/OgreMain/src/OgreParticleSystemManager.cpp"
  "${OGRE}/OgreMain/src/OgrePass.cpp"
  "${OGRE}/OgreMain/src/OgrePatchMesh.cpp"
  "${OGRE}/OgreMain/src/OgrePatchSurface.cpp"
  "${OGRE}/OgreMain/src/OgrePixelFormat.cpp"
  "${OGRE}/OgreMain/src/OgrePlane.cpp"
  "${OGRE}/OgreMain/src/OgrePlatformInformation.cpp"
  "${OGRE}/OgreMain/src/OgrePolygon.cpp"
  "${OGRE}/OgreMain/src/OgrePose.cpp"
  "${OGRE}/OgreMain/src/OgrePrecompiledHeaders.cpp"
  "${OGRE}/OgreMain/src/OgrePredefinedControllers.cpp"
  "${OGRE}/OgreMain/src/OgrePrefabFactory.cpp"
  "${OGRE}/OgreMain/src/OgreProfiler.cpp"
  "${OGRE}/OgreMain/src/OgreProgressiveMesh.cpp"
  "${OGRE}/OgreMain/src/OgreQuaternion.cpp"
  "${OGRE}/OgreMain/src/OgreRectangle2D.cpp"
  "${OGRE}/OgreMain/src/OgreRenderQueue.cpp"
  "${OGRE}/OgreMain/src/OgreRenderQueueInvocation.cpp"
  "${OGRE}/OgreMain/src/OgreRenderQueueSortingGrouping.cpp"
  "${OGRE}/OgreMain/src/OgreRenderSystem.cpp"
  "${OGRE}/OgreMain/src/OgreRenderSystemCapabilities.cpp"
  "${OGRE}/OgreMain/src/OgreRenderTarget.cpp"
  "${OGRE}/OgreMain/src/OgreRenderTexture.cpp"
  "${OGRE}/OgreMain/src/OgreRenderWindow.cpp"
  "${OGRE}/OgreMain/src/OgreResource.cpp"
  "${OGRE}/OgreMain/src/OgreResourceBackgroundQueue.cpp"
  "${OGRE}/OgreMain/src/OgreResourceGroupManager.cpp"
  "${OGRE}/OgreMain/src/OgreResourceManager.cpp"
  "${OGRE}/OgreMain/src/OgreRibbonTrail.cpp"
  "${OGRE}/OgreMain/src/OgreRoot.cpp"
  "${OGRE}/OgreMain/src/OgreRotationSpline.cpp"
  "${OGRE}/OgreMain/src/OgreSceneManager.cpp"
  "${OGRE}/OgreMain/src/OgreSceneManagerEnumerator.cpp"
  "${OGRE}/OgreMain/src/OgreSceneNode.cpp"
  "${OGRE}/OgreMain/src/OgreSceneQuery.cpp"
  "${OGRE}/OgreMain/src/OgreSerializer.cpp"
  "${OGRE}/OgreMain/src/OgreShadowCameraSetup.cpp"
  "${OGRE}/OgreMain/src/OgreShadowCameraSetupFocused.cpp"
  "${OGRE}/OgreMain/src/OgreShadowCameraSetupLiSPSM.cpp"
  "${OGRE}/OgreMain/src/OgreShadowCameraSetupPlaneOptimal.cpp"
  "${OGRE}/OgreMain/src/OgreShadowCaster.cpp"
  "${OGRE}/OgreMain/src/OgreShadowTextureManager.cpp"
  "${OGRE}/OgreMain/src/OgreShadowVolumeExtrudeProgram.cpp"
  "${OGRE}/OgreMain/src/OgreSimpleRenderable.cpp"
  "${OGRE}/OgreMain/src/OgreSimpleSpline.cpp"
  "${OGRE}/OgreMain/src/OgreSkeleton.cpp"
  "${OGRE}/OgreMain/src/OgreSkeletonInstance.cpp"
  "${OGRE}/OgreMain/src/OgreSkeletonManager.cpp"
  "${OGRE}/OgreMain/src/OgreSkeletonSerializer.cpp"
  "${OGRE}/OgreMain/src/OgreStaticGeometry.cpp"
  "${OGRE}/OgreMain/src/OgreString.cpp"
  "${OGRE}/OgreMain/src/OgreStringConverter.cpp"
  "${OGRE}/OgreMain/src/OgreStringInterface.cpp"
  "${OGRE}/OgreMain/src/OgreSubEntity.cpp"
  "${OGRE}/OgreMain/src/OgreSubMesh.cpp"
  "${OGRE}/OgreMain/src/OgreTagPoint.cpp"
  "${OGRE}/OgreMain/src/OgreTechnique.cpp"
  "${OGRE}/OgreMain/src/OgreTextAreaOverlayElement.cpp"
  "${OGRE}/OgreMain/src/OgreTexture.cpp"
  "${OGRE}/OgreMain/src/OgreTextureManager.cpp"
  "${OGRE}/OgreMain/src/OgreTextureUnitState.cpp"
  "${OGRE}/OgreMain/src/WIN32/OgreTimer.cpp"
  "${OGRE}/OgreMain/src/OgreUnifiedHighLevelGpuProgram.cpp"
  "${OGRE}/OgreMain/src/OgreUserDefinedObject.cpp"
  "${OGRE}/OgreMain/src/OgreVector2.cpp"
  "${OGRE}/OgreMain/src/OgreVector3.cpp"
  "${OGRE}/OgreMain/src/OgreVector4.cpp"
  "${OGRE}/OgreMain/src/OgreVertexIndexData.cpp"
  "${OGRE}/OgreMain/src/OgreViewport.cpp"
  "${OGRE}/OgreMain/src/OgreWindowEventUtilities.cpp"
  "${OGRE}/OgreMain/src/OgreWireBoundingBox.cpp"
  "${OGRE}/OgreMain/src/OgreZip.cpp"
  "${OGRE}/OgreMain/src/WIN32/OgreWin32Resources.rc"
)

set(OPENRBX_PARTICLEFX_SOURCES
  "${OGRE}/PlugIns/ParticleFX/src/OgreAreaEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreBoxEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreColourFaderAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreColourFaderAffector2.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreColourImageAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreColourInterpolatorAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreCylinderEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreDeflectorPlaneAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreDirectionRandomiserAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreEllipsoidEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreHollowEllipsoidEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreLinearForceAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreParticleFX.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreParticleFXPlugin.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgrePointEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreRingEmitter.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreRotationAffector.cpp"
  "${OGRE}/PlugIns/ParticleFX/src/OgreScaleAffector.cpp"
)

set(FREEIMAGE "${OGRE}/Dependencies/src/FreeImage/Source")
set(FREETYPE "${OGRE}/Dependencies/src/freetype-2.3.0")
set(ZZIPLIB "${OGRE}/Dependencies/src/zziplib-0.13.49")

file(GLOB OPENRBX_FREEIMAGE_SOURCES
  "${FREEIMAGE}/FreeImage/*.cpp"
  "${FREEIMAGE}/FreeImageToolkit/*.cpp"
  "${FREEIMAGE}/Metadata/*.cpp"
  "${FREEIMAGE}/DeprecationManager/*.cpp"
)
file(GLOB OPENRBX_LIBMNG_SOURCES "${FREEIMAGE}/LibMNG/*.c")
file(GLOB OPENRBX_ZZIPLIB_SOURCES "${ZZIPLIB}/zzip/*.c")


set(OPENRBX_FREETYPE_SOURCES
  "${FREETYPE}/src/autofit/autofit.c"
  "${FREETYPE}/src/bdf/bdf.c"
  "${FREETYPE}/src/cff/cff.c"
  "${FREETYPE}/src/base/ftbase.c"
  "${FREETYPE}/src/base/ftbitmap.c"
  "${FREETYPE}/src/base/ftgasp.c"
  "${FREETYPE}/src/cache/ftcache.c"
  "${FREETYPE}/builds/win32/ftdebug.c"
  "${FREETYPE}/src/base/ftglyph.c"
  "${FREETYPE}/src/gzip/ftgzip.c"
  "${FREETYPE}/src/base/ftinit.c"
  "${FREETYPE}/src/lzw/ftlzw.c"
  "${FREETYPE}/src/base/ftstroke.c"
  "${FREETYPE}/src/base/ftsystem.c"
  "${FREETYPE}/src/smooth/smooth.c"
  "${FREETYPE}/src/base/ftbbox.c"
  "${FREETYPE}/src/base/ftmm.c"
  "${FREETYPE}/src/base/ftpfr.c"
  "${FREETYPE}/src/base/ftsynth.c"
  "${FREETYPE}/src/base/fttype1.c"
  "${FREETYPE}/src/base/ftwinfnt.c"
  "${FREETYPE}/src/pcf/pcf.c"
  "${FREETYPE}/src/pfr/pfr.c"
  "${FREETYPE}/src/psaux/psaux.c"
  "${FREETYPE}/src/pshinter/pshinter.c"
  "${FREETYPE}/src/psnames/psmodule.c"
  "${FREETYPE}/src/raster/raster.c"
  "${FREETYPE}/src/sfnt/sfnt.c"
  "${FREETYPE}/src/truetype/truetype.c"
  "${FREETYPE}/src/type1/type1.c"
  "${FREETYPE}/src/cid/type1cid.c"
  "${FREETYPE}/src/type42/type42.c"
  "${FREETYPE}/src/winfonts/winfnt.c"
)

set(OPENRBX_MBEDTLS_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/mbedtls-build")
set(OPENRBX_MBEDTLS_PREFIX "${OPENRBX_MBEDTLS_BINARY_DIR}/install")
set(OPENRBX_CURL_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/curl-build")
set(OPENRBX_CURL_PREFIX "${OPENRBX_CURL_BINARY_DIR}/install")

if (NOT EXISTS "${OPENRBX_MBEDTLS_PREFIX}/lib/cmake/MbedTLS/MbedTLSConfig.cmake")
  message(STATUS "Building Mbed TLS in ${OPENRBX_MBEDTLS_BINARY_DIR}")
  file(WRITE "${OPENRBX_MBEDTLS_PREFIX}/include/crypto_user_config.h"
    "#define MBEDTLS_THREADING_C\n"
    "#define MBEDTLS_THREADING_ALT\n"
  )
  file(WRITE "${OPENRBX_MBEDTLS_PREFIX}/include/threading_alt.h"
    "typedef void *mbedtls_platform_mutex_t;\n"
    "typedef void *mbedtls_platform_condition_variable_t;\n"
  )
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/mbedtls" -B "${OPENRBX_MBEDTLS_BINARY_DIR}" -G Ninja
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_INSTALL_PREFIX=${OPENRBX_MBEDTLS_PREFIX}
            -DCMAKE_INSTALL_LIBDIR=lib
            ${OPENRBX_TARGET_COMPILER_OPTIONS}
            -DCMAKE_C_STANDARD_INCLUDE_DIRECTORIES=${OPENRBX_MBEDTLS_PREFIX}/include
            -DENABLE_PROGRAMS=OFF
            -DENABLE_TESTING=OFF
            -DMBEDTLS_FATAL_WARNINGS=OFF
            -DTF_PSA_CRYPTO_USER_CONFIG_FILE=${OPENRBX_MBEDTLS_PREFIX}/include/crypto_user_config.h
    RESULT_VARIABLE result
  )
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "Mbed TLS configure failed")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_MBEDTLS_BINARY_DIR}" RESULT_VARIABLE result)
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "Mbed TLS build failed")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --install "${OPENRBX_MBEDTLS_BINARY_DIR}" RESULT_VARIABLE result)
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "Mbed TLS install failed")
  endif()
  file(REMOVE_RECURSE "${OPENRBX_CURL_BINARY_DIR}")
endif()

if (NOT EMSCRIPTEN AND NOT EXISTS "${OPENRBX_CURL_PREFIX}/lib/cmake/CURL/CURLConfig.cmake")
  message(STATUS "Building curl in ${OPENRBX_CURL_BINARY_DIR}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/curl" -B "${OPENRBX_CURL_BINARY_DIR}" -G Ninja
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_INSTALL_PREFIX=${OPENRBX_CURL_PREFIX}
            -DCMAKE_INSTALL_LIBDIR=lib
            -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
            -DCMAKE_DISABLE_FIND_PACKAGE_Perl=ON
            -DBUILD_SHARED_LIBS=OFF
            -DBUILD_STATIC_LIBS=ON
            -DBUILD_CURL_EXE=OFF
            -DBUILD_TESTING=OFF
            -DBUILD_EXAMPLES=OFF
            -DBUILD_LIBCURL_DOCS=OFF
            -DBUILD_MISC_DOCS=OFF
            -DENABLE_CURL_MANUAL=OFF
            -DCURL_USE_PKGCONFIG=OFF
            -DCURL_USE_CMAKECONFIG=ON
            -DCURL_USE_MBEDTLS=ON
            -DMbedTLS_DIR=${OPENRBX_MBEDTLS_PREFIX}/lib/cmake/MbedTLS
            -DCURL_CA_BUNDLE=none
            -DCURL_CA_PATH=none
            -DCURL_ZLIB=OFF
            -DCURL_BROTLI=OFF
            -DCURL_ZSTD=OFF
            -DUSE_NGHTTP2=OFF
            -DUSE_LIBIDN2=OFF
            -DCURL_USE_LIBPSL=OFF
            -DCURL_USE_LIBSSH2=OFF
            -DCURL_DISABLE_LDAP=ON
    RESULT_VARIABLE result
  )
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "curl configure failed")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_CURL_BINARY_DIR}" RESULT_VARIABLE result)
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "curl build failed")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" --install "${OPENRBX_CURL_BINARY_DIR}" RESULT_VARIABLE result)
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "curl install failed")
  endif()
endif()

set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL ON)
find_package(MbedTLS REQUIRED CONFIG PATHS "${OPENRBX_MBEDTLS_PREFIX}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if (NOT EMSCRIPTEN)
  find_package(CURL REQUIRED CONFIG PATHS "${OPENRBX_CURL_PREFIX}" NO_DEFAULT_PATH)
endif()
set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL OFF)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/cacert/cacert.pem" OPENRBX_CACERT HEX)
string(REGEX REPLACE "(..)" "0x\\1," OPENRBX_CACERT "${OPENRBX_CACERT}")
string(REPLACE "0x0a," "0x0a,\n" OPENRBX_CACERT "${OPENRBX_CACERT}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/cacert/cacert.inc" CONTENT "${OPENRBX_CACERT}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cacert/cacert.pem")
add_library(cacert INTERFACE)
target_include_directories(cacert INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/cacert")

set(OPENRBX_SLANG_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/slang-build")
set(OPENRBX_SLANGC "${OPENRBX_SLANG_BINARY_DIR}/Release/bin/slangc${CMAKE_HOST_EXECUTABLE_SUFFIX}")
set(OPENRBX_SLANGC "${OPENRBX_SLANGC}" PARENT_SCOPE)

if (NOT EXISTS "${OPENRBX_SLANGC}")
  message(STATUS "Building slangc in ${OPENRBX_SLANG_BINARY_DIR}")
  set(OPENRBX_SLANG_EXTRA_ARGS)
  if (MSVC)
    list(APPEND OPENRBX_SLANG_EXTRA_ARGS
      "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS} /utf-8"
      "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS} /utf-8"
    )
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/slang" -B "${OPENRBX_SLANG_BINARY_DIR}" -G Ninja
            -DCMAKE_BUILD_TYPE=Release
            ${OPENRBX_HOST_COMPILER_OPTIONS}
            ${OPENRBX_SLANG_EXTRA_ARGS}
            -DSLANG_LIB_TYPE=STATIC
            -DSLANG_ENABLE_RELEASE_DEBUG_INFO=OFF
            -DSLANG_ENABLE_SPLIT_DEBUG_INFO=OFF
            -DSLANG_SLANG_LLVM_FLAVOR=DISABLE
            -DSLANG_OVERRIDE_VULKAN_HEADERS_PATH=${CMAKE_CURRENT_SOURCE_DIR}
            -DVULKAN_HEADERS_ENABLE_MODULE=OFF
            -DSLANG_EXCLUDE_DAWN=ON
            -DSLANG_EXCLUDE_TINT=ON
            -DSLANG_ENABLE_DXIL=OFF
            -DSLANG_ENABLE_SLANG_GLSLANG=OFF
            -DSLANG_ENABLE_MIMALLOC=OFF
            -DSLANG_ENABLE_GFX=OFF
            -DSLANG_ENABLE_SLANG_RHI=OFF
            -DSLANG_ENABLE_SLANGD=OFF
            -DSLANG_ENABLE_SLANGI=OFF
            -DSLANG_ENABLE_SLANGRT=OFF
            -DSLANG_ENABLE_SLANG_PROXY=OFF
            -DSLANG_ENABLE_RECORD_REPLAY=OFF
            -DSLANG_ENABLE_REPLAYER=OFF
            -DSLANG_ENABLE_TESTS=OFF
            -DSLANG_ENABLE_EXAMPLES=OFF
            -DSLANG_ENABLE_CUDA=OFF
            -DSLANG_ENABLE_OPTIX=OFF
            -DSLANG_ENABLE_NVAPI=OFF
            -DSLANG_ENABLE_AFTERMATH=OFF
            -DSLANG_ENABLE_XLIB=OFF
    RESULT_VARIABLE result
  )
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "Slang configure failed")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_SLANG_BINARY_DIR}" --target slangc
    RESULT_VARIABLE result
  )
  if (NOT result EQUAL 0)
    message(FATAL_ERROR "Slang build failed")
  endif()
endif()

if (NOT EMSCRIPTEN)
  add_library(vulkan_headers INTERFACE)
  target_include_directories(vulkan_headers INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/vulkan/include")

  add_library(volk STATIC volk/volk.c)
  target_include_directories(volk PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/volk")
  target_link_libraries(volk PUBLIC vulkan_headers ${CMAKE_DL_LIBS})
  target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)

  add_library(vma INTERFACE)
  target_include_directories(vma INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/VulkanMemoryAllocator/include")
  target_link_libraries(vma INTERFACE vulkan_headers)

  set(OPENRBX_LLVM_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/llvm-build/build")
  set(OPENRBX_LLVM_PREFIX "${CMAKE_BINARY_DIR}/3rdparty/llvm-build/install")
  set(OPENRBX_LLVM_CONFIG "${OPENRBX_LLVM_PREFIX}/bin/llvm-config${CMAKE_EXECUTABLE_SUFFIX}")
  set(OPENRBX_GLSLANG_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/glslang-build")
  set(OPENRBX_GLSLANG "${OPENRBX_GLSLANG_BINARY_DIR}/StandAlone/glslang${CMAKE_EXECUTABLE_SUFFIX}")
  set(OPENRBX_MESA_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/mesa-build")
  set(OPENRBX_MESA_PREFIX "${OPENRBX_MESA_BINARY_DIR}/install")
  if (WIN32)
    set(OPENRBX_LAVAPIPE "${OPENRBX_MESA_PREFIX}/bin/vulkan_lvp.dll")
  else()
    set(OPENRBX_LAVAPIPE "${OPENRBX_MESA_PREFIX}/lib/libvulkan_lvp.so")
  endif()

  if (NOT EXISTS "${OPENRBX_LAVAPIPE}")
    if (NOT EXISTS "${OPENRBX_LLVM_CONFIG}")
      message(STATUS "Building LLVM in ${OPENRBX_LLVM_BINARY_DIR}")
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/llvm-project/llvm" -B "${OPENRBX_LLVM_BINARY_DIR}" -G Ninja
                -DCMAKE_BUILD_TYPE=Release
                -DCMAKE_INSTALL_PREFIX=${OPENRBX_LLVM_PREFIX}
                -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
                -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
                -DLLVM_TARGETS_TO_BUILD=host
                -DLLVM_INCLUDE_TESTS=OFF
                -DLLVM_INCLUDE_BENCHMARKS=OFF
                -DLLVM_INCLUDE_EXAMPLES=OFF
                -DLLVM_INCLUDE_DOCS=OFF
                -DLLVM_INCLUDE_UTILS=OFF
                -DLLVM_INCLUDE_RUNTIMES=OFF
                -DLLVM_BUILD_UTILS=OFF
                -DLLVM_ENABLE_BINDINGS=OFF
                -DLLVM_ENABLE_ZLIB=OFF
                -DLLVM_ENABLE_ZSTD=OFF
                -DLLVM_ENABLE_LIBXML2=OFF
                -DLLVM_ENABLE_LIBEDIT=OFF
                -DLLVM_ENABLE_LIBPFM=OFF
                -DLLVM_ENABLE_DIA_SDK=OFF
                -DLLVM_ENABLE_HTTPLIB=OFF
                -DLLVM_ENABLE_CURL=OFF
                -DLLVM_ENABLE_Z3_SOLVER=OFF
                "-DLLVM_DISTRIBUTION_COMPONENTS=llvm-config;llvm-headers;llvm-libraries;cmake-exports"
        RESULT_VARIABLE result
      )
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "LLVM configure failed")
      endif()
      execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_LLVM_BINARY_DIR}" --target install-distribution
                      RESULT_VARIABLE result)
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "LLVM build failed")
      endif()
    endif()

    if (NOT EXISTS "${OPENRBX_GLSLANG}")
      message(STATUS "Building glslang in ${OPENRBX_GLSLANG_BINARY_DIR}")
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_SOURCE_DIR}/glslang" -B "${OPENRBX_GLSLANG_BINARY_DIR}" -G Ninja
                -DCMAKE_BUILD_TYPE=Release
                -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
                -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
                -DENABLE_OPT=OFF
                -DENABLE_HLSL=OFF
                -DENABLE_PCH=OFF
                -DGLSLANG_TESTS=OFF
                -DBUILD_EXTERNAL=OFF
                -DGLSLANG_ENABLE_INSTALL=OFF
                -DENABLE_GLSLANG_JS=OFF
        RESULT_VARIABLE result
      )
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "glslang configure failed")
      endif()
      execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_GLSLANG_BINARY_DIR}" --target glslang-standalone
                      RESULT_VARIABLE result)
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "glslang build failed")
      endif()
    endif()

    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(OPENRBX_MESA_NATIVE "${CMAKE_BINARY_DIR}/3rdparty/mesa-native.ini")
    set(OPENRBX_MESA_PYTHONPATH
      "${CMAKE_CURRENT_SOURCE_DIR}/mako" "${CMAKE_CURRENT_SOURCE_DIR}/markupsafe"
      "${CMAKE_CURRENT_SOURCE_DIR}/packaging" "${CMAKE_CURRENT_SOURCE_DIR}/pyyaml"
    )

    if (WIN32)
      set(OPENRBX_FLEXBISON_BINARY_DIR "${CMAKE_BINARY_DIR}/3rdparty/winflexbison-build")
      file(WRITE "${OPENRBX_FLEXBISON_BINARY_DIR}/src/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.16)\n"
        "project(winflexbison C CXX)\n"
        "add_compile_options(/utf-8)\n"
        "add_subdirectory(\"${CMAKE_CURRENT_SOURCE_DIR}/winflexbison\" winflexbison)\n"
      )
      message(STATUS "Building winflexbison in ${OPENRBX_FLEXBISON_BINARY_DIR}")
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${OPENRBX_FLEXBISON_BINARY_DIR}/src" -B "${OPENRBX_FLEXBISON_BINARY_DIR}" -G Ninja
                -DCMAKE_BUILD_TYPE=Release
                -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
                -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
        RESULT_VARIABLE result
      )
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "winflexbison configure failed")
      endif()
      execute_process(COMMAND "${CMAKE_COMMAND}" --build "${OPENRBX_FLEXBISON_BINARY_DIR}" --target win_flex win_bison
                      RESULT_VARIABLE result)
      if (NOT result EQUAL 0)
        message(FATAL_ERROR "winflexbison build failed")
      endif()
      set(OPENRBX_FLEX "${OPENRBX_FLEXBISON_BINARY_DIR}/winflexbison/flex/win_flex.exe")
      set(OPENRBX_BISON "${OPENRBX_FLEXBISON_BINARY_DIR}/winflexbison/bison/win_bison.exe")
      set(OPENRBX_MESA_OPTIONS -Db_vscrt=md -Dplatforms=windows)
    else()
      find_program(OPENRBX_FLEX flex REQUIRED)
      find_program(OPENRBX_BISON bison REQUIRED)
      string(REPLACE ";" ":" OPENRBX_MESA_PYTHONPATH "${OPENRBX_MESA_PYTHONPATH}")
      set(OPENRBX_MESA_OPTIONS -Dplatforms= -Dstrip=true)
    endif()

    file(WRITE "${OPENRBX_MESA_NATIVE}"
      "[binaries]\n"
      "llvm-config = '${OPENRBX_LLVM_CONFIG}'\n"
      "flex = '${OPENRBX_FLEX}'\n"
      "bison = '${OPENRBX_BISON}'\n"
      "glslangValidator = '${OPENRBX_GLSLANG}'\n"
    )
    message(STATUS "Building Mesa in ${OPENRBX_MESA_BINARY_DIR}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E env "NINJA=${CMAKE_MAKE_PROGRAM}" PYTHONDONTWRITEBYTECODE=1
              "PYTHONPATH=${OPENRBX_MESA_PYTHONPATH}" "CC=${CMAKE_C_COMPILER}" "CXX=${CMAKE_CXX_COMPILER}"
              "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/meson/meson.py"
              setup "${OPENRBX_MESA_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/mesa"
              --wipe --native-file "${OPENRBX_MESA_NATIVE}" --wrap-mode=nodownload --backend=ninja
              --buildtype=release -Db_ndebug=true --prefix=${OPENRBX_MESA_PREFIX} --libdir=lib ${OPENRBX_MESA_OPTIONS}
              -Dgallium-drivers=llvmpipe -Dvulkan-drivers=swrast -Dvulkan-layers= -Dllvm=enabled -Dshared-llvm=disabled
              -Dcpp_rtti=false -Dopengl=false -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dglx=disabled
              -Dgbm=disabled -Dglvnd=disabled -Dgallium-va=disabled -Dgallium-mediafoundation=disabled
              -Dgallium-rusticl=false -Dvideo-codecs= -Dgallium-d3d12-video=disabled -Dgallium-d3d12-graphics=disabled
              -Dmicrosoft-clc=disabled -Dspirv-to-dxil=false -Dspirv-tools=disabled -Dteflon=false -Dzlib=disabled
              -Dzstd=disabled -Dexpat=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled
              -Dbuild-tests=false -Dshader-cache=disabled -Dtools= -Dhtml-docs=disabled -Dxmlconfig=disabled
              -Dperfetto=false -Dsysprof=false -Dgpuvis=false -Dtorx=false
      RESULT_VARIABLE result
    )
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "Mesa configure failed")
    endif()
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E env "NINJA=${CMAKE_MAKE_PROGRAM}" PYTHONDONTWRITEBYTECODE=1
              "PYTHONPATH=${OPENRBX_MESA_PYTHONPATH}" "CC=${CMAKE_C_COMPILER}" "CXX=${CMAKE_CXX_COMPILER}"
              "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/meson/meson.py"
              install -C "${OPENRBX_MESA_BINARY_DIR}"
      RESULT_VARIABLE result
    )
    if (NOT result EQUAL 0)
      message(FATAL_ERROR "Mesa build failed")
    endif()
  endif()

  add_library(lavapipe SHARED IMPORTED GLOBAL)
  set_target_properties(lavapipe PROPERTIES IMPORTED_LOCATION "${OPENRBX_LAVAPIPE}")
  if (WIN32)
    set_target_properties(lavapipe PROPERTIES IMPORTED_IMPLIB "${OPENRBX_MESA_PREFIX}/lib/vulkan_lvp.lib")
  endif()
endif()

if (NOT WIN32)
  if (EMSCRIPTEN)
    set(OPENRBX_OGRE_LINUX_DEFINITIONS NDEBUG ZZIP_OMIT_CONFIG_H _LARGEFILE64_SOURCE)
    set(OPENRBX_OGRE_LIBRARY_TYPE STATIC)
  else()
    set(OPENRBX_OGRE_LINUX_DEFINITIONS NDEBUG OGRE_GUI_GLX ZZIP_OMIT_CONFIG_H _LARGEFILE64_SOURCE XTSTRINGDEFINES)
    set(OPENRBX_OGRE_LIBRARY_TYPE SHARED)
  endif()
  set(OPENRBX_ZZIP_LINUX_DEFINITIONS
    _LARGEFILE64_SOURCE ZZIP_OMIT_CONFIG_H ZZIP_HAVE_UNISTD_H ZZIP_HAVE_STDINT_H ZZIP_HAVE_STRING_H ZZIP_HAVE_STDLIB_H
    ZZIP_HAVE_SYS_STAT_H ZZIP_HAVE_SYS_TYPES_H ZZIP_HAVE_DIRENT_H ZZIP_HAVE_SYS_MMAN_H ZZIP_HAVE_ZLIB_H
    ZZIP_HAVE_STRCASECMP
  )

  add_library(libmng STATIC ${OPENRBX_LIBMNG_SOURCES})
  add_library(freeimage STATIC ${OPENRBX_FREEIMAGE_SOURCES})
  target_link_libraries(libmng PRIVATE zlib libjpeg)
  target_compile_options(libmng PRIVATE -Wno-incompatible-pointer-types)
  target_include_directories(freeimage PRIVATE "${FREEIMAGE}" "${FREEIMAGE}/DeprecationManager")
  target_compile_definitions(freeimage PRIVATE NDEBUG FREEIMAGE_LIB)
  target_link_libraries(freeimage PRIVATE zlib libjpeg libpng libtiff libmng)

  add_library(freetype STATIC ${OPENRBX_FREETYPE_SOURCES})
  target_include_directories(freetype PRIVATE "${FREETYPE}/include")
  target_compile_definitions(freetype PRIVATE NDEBUG FT2_BUILD_LIBRARY)

  add_library(zziplib STATIC ${OPENRBX_ZZIPLIB_SOURCES})
  target_include_directories(zziplib PRIVATE "${ZZIPLIB}")
  target_compile_definitions(zziplib PRIVATE NDEBUG ${OPENRBX_ZZIP_LINUX_DEFINITIONS})
  target_link_libraries(zziplib PRIVATE zlib)

  set_target_properties(libmng freeimage freetype zziplib PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 99
    CXX_STANDARD 14
  )

  set(OPENRBX_OGREMAIN_LINUX_SOURCES ${OPENRBX_OGREMAIN_SOURCES})
  list(FILTER OPENRBX_OGREMAIN_LINUX_SOURCES EXCLUDE REGEX "/WIN32/")
  list(APPEND OPENRBX_OGREMAIN_LINUX_SOURCES
    "${OGRE}/OgreMain/src/GLX/OgreTimer.cpp"
    "${OGRE}/OgreMain/src/OgreSearchOps.cpp"
  )
  if (NOT EMSCRIPTEN)
    list(APPEND OPENRBX_OGREMAIN_LINUX_SOURCES
      "${OGRE}/OgreMain/src/GLX/OgreConfigDialog.cpp"
      "${OGRE}/OgreMain/src/GLX/OgreErrorDialog.cpp"
    )
  endif()
  add_library(rgmain ${OPENRBX_OGRE_LIBRARY_TYPE} ${OPENRBX_OGREMAIN_LINUX_SOURCES})
  target_include_directories(rgmain PRIVATE
    "${OGRE}/OgreMain/include"
    "${FREEIMAGE}"
    "${FREETYPE}/include"
    "${ZZIPLIB}"
  )
  target_compile_definitions(rgmain PRIVATE ${OPENRBX_OGRE_LINUX_DEFINITIONS} OGRE_NONCLIENT_BUILD FREEIMAGE_LIB)
  target_link_libraries(rgmain PRIVATE zziplib zlib freetype freeimage)
  if (NOT EMSCRIPTEN)
    target_link_libraries(rgmain PRIVATE X11::X11 X11::Xt X11::Xaw ${CMAKE_DL_LIBS})
    target_link_options(rgmain PRIVATE "LINKER:--exclude-libs,ALL")
  endif()

  add_library(rgpar ${OPENRBX_OGRE_LIBRARY_TYPE} ${OPENRBX_PARTICLEFX_SOURCES})
  target_include_directories(rgpar PRIVATE
    "${OGRE}/PlugIns/ParticleFX/include"
    "${OGRE}/OgreMain/include"
  )
  target_compile_definitions(rgpar PRIVATE ${OPENRBX_OGRE_LINUX_DEFINITIONS})
  target_link_libraries(rgpar PRIVATE rgmain)

  set_target_properties(rgmain rgpar PROPERTIES
    PREFIX ""
    CXX_STANDARD 14
    LIBRARY_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "$ORIGIN"
  )

  return()
endif()

set(OPENRBX_OGRE_COMPILE_OPTIONS /Ob2 /Oi /Ot /Oy /GT /GF /EHsc /GS- /Gy /fp:fast /GR /W3)
set(OPENRBX_OGRE_LINK_OPTIONS /INCREMENTAL:NO /OPT:REF /OPT:ICF)

add_library(libmng STATIC ${OPENRBX_LIBMNG_SOURCES})
add_library(freeimage STATIC ${OPENRBX_FREEIMAGE_SOURCES})
target_compile_definitions(libmng PRIVATE WIN32 NDEBUG _LIB)
target_compile_options(libmng PRIVATE /O2 /Ob2)
target_link_libraries(libmng PRIVATE zlib libjpeg)
target_include_directories(freeimage PRIVATE "${FREEIMAGE}" "${FREEIMAGE}/DeprecationManager")
target_compile_definitions(freeimage PRIVATE WIN32 NDEBUG FREEIMAGE_LIB _SECURE_NO_DEPRECATE)
target_compile_options(freeimage PRIVATE /O2 /Ob2 /EHs)
target_link_libraries(freeimage PRIVATE zlib libjpeg libpng libtiff libmng)

add_library(freetype STATIC ${OPENRBX_FREETYPE_SOURCES})
target_include_directories(freetype PRIVATE "${FREETYPE}/include")
target_compile_definitions(freetype PRIVATE NDEBUG WIN32 _LIB FT2_BUILD_LIBRARY)
target_compile_options(freetype PRIVATE /O2 /Ob1)

add_library(zziplib STATIC ${OPENRBX_ZZIPLIB_SOURCES})
target_include_directories(zziplib PRIVATE "${ZZIPLIB}")
target_compile_definitions(zziplib PRIVATE WIN32 NDEBUG _LIB)
target_compile_options(zziplib PRIVATE /O2 /Ob1)
target_link_libraries(zziplib PRIVATE zlib)

set_target_properties(libmng freeimage freetype zziplib PROPERTIES
  MSVC_RUNTIME_LIBRARY "MultiThreadedDLL"
)

add_library(rgmain SHARED ${OPENRBX_OGREMAIN_SOURCES})
target_include_directories(rgmain PRIVATE
  "${OGRE}/OgreMain/include"
  "${FREEIMAGE}"
  "${FREETYPE}/include"
  "${ZZIPLIB}"
)
target_compile_definitions(rgmain PRIVATE WIN32 NDEBUG _USRDLL _MT OGRE_NONCLIENT_BUILD FREEIMAGE_LIB _MBCS)
target_compile_options(rgmain PRIVATE /O2 ${OPENRBX_OGRE_COMPILE_OPTIONS})
if (NOT CMAKE_CXX_COMPILER_LAUNCHER)
  target_precompile_headers(rgmain PRIVATE "${OGRE}/OgreMain/include/OgreStableHeaders.h")
endif()
target_link_options(rgmain PRIVATE ${OPENRBX_OGRE_LINK_OPTIONS} /SUBSYSTEM:CONSOLE)
target_link_libraries(rgmain PRIVATE zziplib zlib freetype freeimage)

add_library(rgpar SHARED ${OPENRBX_PARTICLEFX_SOURCES})
target_include_directories(rgpar PRIVATE
  "${OGRE}/PlugIns/ParticleFX/include"
  "${OGRE}/OgreMain/include"
)
target_compile_definitions(rgpar PRIVATE WIN32 NDEBUG _WINDOWS _USRDLL OGRE_PARTICLEFXPLUGIN_EXPORTS)
target_compile_options(rgpar PRIVATE /O2 ${OPENRBX_OGRE_COMPILE_OPTIONS} /GL)
target_link_options(rgpar PRIVATE ${OPENRBX_OGRE_LINK_OPTIONS} /SUBSYSTEM:WINDOWS /LTCG)
target_link_libraries(rgpar PRIVATE rgmain)

set_target_properties(rgmain rgpar PROPERTIES
  VERSION 0.99
  MSVC_RUNTIME_LIBRARY "MultiThreadedDLL"
  RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
)
