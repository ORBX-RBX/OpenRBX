cmake_minimum_required(VERSION 3.25...4.2 FATAL_ERROR)

cmake_policy(SET CMP0091 NEW)

project(openrbx C CXX)

include(CheckCXXSourceCompiles)
include(CMakeDependentOption)
include(CMakePushCheckState)

if (EMSCRIPTEN)
  add_compile_options(-pthread -fwasm-exceptions)
  add_link_options(-pthread -fwasm-exceptions)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
option(ENABLE_CLANG_TIDY "Enable clang-tidy")
if (ENABLE_CLANG_TIDY)
  find_program(CLANG_TIDY_BIN NAMES "clang-tidy")
  set(CMAKE_C_CLANG_TIDY "${CLANG_TIDY_BIN}")
  set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_BIN}" "--extra-arg=/EHsc" "--extra-arg=/std:c++latest")

  set_source_files_properties(Client/App/v8world/Contact.cpp PROPERTIES SKIP_LINTING ON)
endif()

if (NOT EMSCRIPTEN AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "OpenRBX only builds 64-bit binaries")
endif()

function(add_cxx_warning WARNING)
  if (OPENRBX_WERROR)
    set(compiler_option "-Werror=${WARNING}")
  else()
    set(compiler_option "-W${WARNING}")
  endif()
  string(MAKE_C_IDENTIFIER "COMPILER_SUPPORTS${compiler_option}" varname)

  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_FLAGS "${compiler_option} ")
  if (MSVC)
    string(APPEND CMAKE_REQUIRED_FLAGS "/WX")
  else()
    string(APPEND CMAKE_REQUIRED_FLAGS "-Werror")
  endif()
  check_cxx_source_compiles("int main() { return 0; }" ${varname})
  cmake_pop_check_state()

  if (${varname})
    set(OPENRBX_WARNING_OPTIONS ${OPENRBX_WARNING_OPTIONS} ${compiler_option} PARENT_SCOPE)
  endif()
endfunction()

function(openrbx_compile_defaults NAME)
  if (OPENRBX_WARNING_OPTIONS)
    target_compile_options(${NAME} PRIVATE ${OPENRBX_WARNING_OPTIONS})
  endif()
  if (MSVC)
    target_compile_options(${NAME} PRIVATE /W3)
    target_compile_definitions(${NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
  endif()
endfunction()

option(OPENRBX_WERROR "Treat warnings as errors" OFF)

add_cxx_warning(parentheses)


set(OPENRBX_3RDPARTY "${PROJECT_SOURCE_DIR}/3rdparty")

set(OPENRBX_G3D_INCLUDE_DIR   "${PROJECT_SOURCE_DIR}/Client/Rendering/g3d/include")

set(OPENRBX_RUNTIME_FILES
  Client/Common/AppSettings.xml
  Client/Studio/ReflectionMetadata.xml
  Client/Common/copyrights.txt
)
if (NOT WIN32)
  set(THREADS_PREFER_PTHREAD_FLAG ON)
  find_package(Threads REQUIRED)
  if (NOT EMSCRIPTEN)
    find_package(X11 REQUIRED)
  endif()
endif()
set(OPENRBX_RUNTIME_OUTPUTS)
foreach(file ${OPENRBX_RUNTIME_FILES})
  get_filename_component(name "${file}" NAME)
  add_custom_command(OUTPUT "${PROJECT_BINARY_DIR}/${name}"
    COMMAND "${CMAKE_COMMAND}" -E copy "${PROJECT_SOURCE_DIR}/${file}" "${PROJECT_BINARY_DIR}"
    DEPENDS "${PROJECT_SOURCE_DIR}/${file}"
  )
  list(APPEND OPENRBX_RUNTIME_OUTPUTS "${PROJECT_BINARY_DIR}/${name}")
endforeach()
add_custom_target(runtime_files DEPENDS ${OPENRBX_RUNTIME_OUTPUTS})

add_subdirectory(3rdparty)

if (NOT EMSCRIPTEN)
  find_package(Qt6 REQUIRED COMPONENTS Widgets Core5Compat)

  file(GLOB OPENRBX_SCINTILLA_SOURCES
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/src/*.cxx"
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/qt/ScintillaEditBase/*.cpp"
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/qt/ScintillaEditBase/*.h"
    "${PROJECT_SOURCE_DIR}/3rdparty/lexilla/src/Lexilla.cxx"
    "${PROJECT_SOURCE_DIR}/3rdparty/lexilla/lexlib/*.cxx"
    "${PROJECT_SOURCE_DIR}/3rdparty/lexilla/lexers/*.cxx"
  )
  add_library(scintilla STATIC ${OPENRBX_SCINTILLA_SOURCES})
  set_target_properties(scintilla PROPERTIES AUTOMOC ON CXX_STANDARD 17)
  target_compile_definitions(scintilla PRIVATE SCINTILLA_QT=1 SCI_LEXER=1 LEXILLA_NO_EXPORT=1 _CRT_SECURE_NO_DEPRECATE=1)
  target_compile_definitions(scintilla PUBLIC EXPORT_IMPORT_API=)
  target_include_directories(scintilla PUBLIC
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/include"
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/src"
    "${PROJECT_SOURCE_DIR}/3rdparty/scintilla/qt/ScintillaEditBase"
    "${PROJECT_SOURCE_DIR}/3rdparty/lexilla/include"
  )
  target_include_directories(scintilla PRIVATE "${PROJECT_SOURCE_DIR}/3rdparty/lexilla/lexlib")
  target_link_libraries(scintilla PUBLIC Qt6::Widgets Qt6::Core5Compat)
endif()

set(OPENRBX_APP_SOURCES
  Client/App/security/SecurityContext.cpp
  Client/App/v8datamodel/GuiBuilder.cpp
  Client/App/v8datamodel/Hopper.cpp
  Client/App/gui/Button.cpp
  Client/App/gui/ChatOutput.cpp
  Client/App/gui/ChatWidget.cpp
  Client/App/gui/EmoteMenu.cpp
  Client/App/gui/ArrowPanel.cpp
  Client/App/gui/EquationDisplay.cpp
  Client/App/gui/GUI.cpp
  Client/App/gui/HealthHud.cpp
  Client/App/gui/GuiDraw.cpp
  Client/App/gui/MenuItem.cpp
  Client/App/gui/ProfanityFilter.cpp
  Client/App/gui/ScoreHud.cpp
  Client/App/gui/Widget.cpp
  Client/App/humanoid/Humanoid.cpp
  Client/App/reflection/reflection_function.cpp
  Client/App/reflection/reflection_object.cpp
  Client/App/reflection/reflection_property.cpp
  Client/App/reflection/signal.cpp
  Client/App/reflection/type.cpp
  Client/App/util/Debug.cpp
  Client/App/v8tree/enumproperty.cpp
  Client/App/v8xml/XmlElement.cpp
  Client/App/v8xml/SerializerV2.cpp
  Client/App/v8xml/XmlSerializer.cpp
  Client/App/util/IRenderable.cpp
  Client/App/v8tree/Instance.cpp
  Client/App/v8tree/Verb.cpp
  Client/App/util/Thread.cpp
  Client/App/util/ExponentialRunningAverage.cpp
  Client/App/util/Extents.cpp
  Client/App/util/Face.cpp
  Client/App/util/FileSystem.cpp
  Client/App/util/FrameInterpolator.cpp
  Client/App/util/Guid.cpp
  Client/App/util/Handle.cpp
  Client/App/util/Hash.cpp
  Client/App/util/Http.cpp
  Client/App/util/IndexBox.cpp
  Client/App/util/Log.cpp
  Client/App/util/Math.cpp
  Client/App/util/MeshId.cpp
  Client/App/util/Name.cpp
  Client/App/util/NormalId.cpp
  Client/App/util/Quaternion.cpp
  Client/App/util/ContentProvider.cpp
  Client/App/util/Utilities.cpp
  Client/App/util/Profiling.cpp
  Client/App/util/Rect.cpp
  Client/App/util/RunningAverage.cpp
  Client/App/util/standardout.cpp
  Client/App/v8kernel/Body.cpp
  Client/App/util/Debug.cpp
  Client/App/v8datamodel/Accoutrement.cpp
  Client/App/v8datamodel/BrickColor.cpp
  Client/App/v8datamodel/custommesh.cpp
  Client/App/v8datamodel/Decal.cpp
  Client/App/v8datamodel/Enums.cpp
  Client/App/v8datamodel/TimeState.cpp
  Client/App/v8datamodel/IEquipable.cpp
  Client/App/v8datamodel/Team.cpp
  Client/App/v8datamodel/Flag.cpp
  Client/App/v8datamodel/FlagStand.cpp
  Client/App/v8datamodel/DebugSettings.cpp
  Client/App/v8datamodel/FaceInstance.cpp
  Client/App/v8datamodel/Feature.cpp
  Client/App/v8datamodel/ICharacterSubject.cpp
  Client/App/v8datamodel/ModelInstance.cpp
  Client/App/v8datamodel/RootInstance.cpp
  Client/App/v8datamodel/JointInstance.cpp
  Client/App/v8datamodel/Message.cpp
  Client/App/v8datamodel/PVInstance.cpp
  Client/App/v8datamodel/PartInstance.cpp
  Client/App/v8datamodel/SpawnLocation.cpp
  Client/App/v8datamodel/Tool.cpp
  Client/App/v8datamodel/Workspace.cpp
  Client/App/v8kernel/Cofm.cpp
  Client/App/v8kernel/Connector.cpp
  Client/App/v8kernel/Constants.cpp
  Client/App/v8kernel/Kernel.cpp
  Client/App/v8kernel/Link.cpp
  Client/App/v8kernel/Pair.cpp
  Client/App/v8kernel/Point.cpp
  Client/App/v8kernel/SimBody.cpp
  Client/App/v8world/Assembly2.cpp
  Client/App/v8world/AssemblyStage2.cpp
  Client/App/v8world/Ball.cpp
  Client/App/v8world/Block.cpp
  Client/App/v8world/Clump2.cpp
  Client/App/v8world/ClumpStage2.cpp
  Client/App/v8world/ContactManager.cpp
  Client/App/v8world/Contact.cpp
  Client/App/v8world/ContactPairMap.cpp
  Client/App/v8world/Controller.cpp
  Client/App/v8world/Edge.cpp
  Client/App/v8world/IMoving.cpp
  Client/App/v8world/GlueJoint.cpp
  Client/App/v8world/IPipelined.cpp
  Client/App/v8world/IWorldStage.cpp
  Client/App/v8world/Joint.cpp
  Client/App/v8world/JointBuilder.cpp
  Client/App/v8world/JointStage.cpp
  Client/App/v8world/MacroTypes.cpp
  Client/App/v8world/Mechanism.cpp
  Client/App/v8world/MotorJoint.cpp
  Client/App/v8world/MultiJoint.cpp
  Client/App/v8world/Primitive.cpp
  Client/App/v8world/SimJobStage.cpp
  Client/App/v8world/SleepStage2.cpp
  Client/App/v8world/RigidJoint.cpp
  Client/App/v8world/RotateJoint.cpp
  Client/App/v8world/SnapJoint.cpp
  Client/App/v8world/WeldJoint.cpp
  Client/App/v8world/SpatialHash.cpp
  Client/App/v8world/World.cpp
  Client/App/util/Timer.cpp
  Client/App/util/Units.cpp
  Client/App/util/UserInputBase.cpp
  Client/App/util/WorkerPool.cpp
  Client/App/humanoid/Balancing.cpp
  Client/App/humanoid/FallingDown.cpp
  Client/App/humanoid/Flying.cpp
  Client/App/humanoid/Freefall.cpp
  Client/App/humanoid/GettingUp.cpp
  Client/App/humanoid/Jumping.cpp
  Client/App/humanoid/Running.cpp
  Client/App/humanoid/Seated.cpp
  Client/App/script/LuaAtomicClasses.cpp
  Client/App/script/LuaSignalBridge.cpp
  Client/App/script/LuaInstanceBridge.cpp
  Client/App/script/LuaLibraries.cpp
  Client/App/script/LuaMemory.cpp
  Client/App/script/Script.cpp
  Client/App/script/ScriptEvent.cpp
  Client/App/script/ThreadRef.cpp
  Client/App/script/ScriptContext.cpp
  Client/App/tool/DragTool.cpp
  Client/App/tool/DragUtilities.cpp
  Client/App/tool/Dragger.cpp
  Client/App/tool/GroupDragTool.cpp
  Client/App/tool/MegaDragger.cpp
  Client/App/tool/NullTool.cpp
  Client/App/tool/PartDragTool.cpp
  Client/App/tool/RunDragger.cpp
  Client/App/tool/ToolsArrow.cpp
  Client/App/tool/ToolsSurface.cpp
  Client/App/util/RunStateOwner.cpp
  Client/App/util/AudioSystem.cpp
  Client/App/util/Sound.cpp
  Client/App/util/SoundWorld.cpp
  Client/App/v8datamodel/Backpack.cpp
  Client/App/v8datamodel/Camera.cpp
  Client/App/v8datamodel/CharacterAppearance.cpp
  Client/App/v8datamodel/Commands.cpp
  Client/App/v8datamodel/DataModel.cpp
  Client/App/v8datamodel/DebrisService.cpp
  Client/App/v8datamodel/Explosion.cpp
  Client/App/v8datamodel/Filters.cpp
  Client/App/v8datamodel/ForceField.cpp
  Client/App/v8datamodel/GameSettings.cpp
  Client/App/v8datamodel/GeometryService.cpp
  Client/App/v8datamodel/GlobalSettings.cpp
  Client/App/v8datamodel/Gyro.cpp
  Client/App/v8datamodel/ICameraOwner.cpp
  Client/App/v8datamodel/JointsService.cpp
  Client/App/v8datamodel/Lighting.cpp
  Client/App/v8datamodel/LocakBackpack.cpp
  Client/App/v8datamodel/Mouse.cpp
  Client/App/v8datamodel/MouseCommand.cpp
  Client/App/v8datamodel/SafeChat.cpp
  Client/App/v8datamodel/ScriptMouseCommand.cpp
  Client/App/v8datamodel/Seat.cpp
  Client/App/v8datamodel/Selection.cpp
  Client/App/v8datamodel/Stats.cpp
  Client/App/v8datamodel/Surface.cpp
  Client/App/v8datamodel/Surfaces.cpp
  Client/App/v8datamodel/Sky.cpp
  Client/App/v8datamodel/Teams.cpp
  Client/App/v8datamodel/TimerService.cpp
  Client/App/v8datamodel/ToolMouseCommand.cpp
  Client/App/v8datamodel/ToolsPart.cpp
  Client/App/v8datamodel/UserController.cpp
  Client/App/v8datamodel/Value.cpp
  Client/App/v8datamodel/Visit.cpp
  Client/App/v8datamodel/DocumentVerbs.cpp
  Client/App/v8datamodel/factoryregistration.cpp
  Client/App/v8tree/Service.cpp
)
set(OPENRBX_NETWORK_SOURCES
  Client/Network/Player.cpp
  Client/Network/Players.cpp
  Client/Network/API.cpp
  Client/Network/BitStream.cpp
  Client/Network/Client.cpp
  Client/Network/ClientPhysics.cpp
  Client/Network/CrashReporter.cpp
  Client/Network/NetworkSettings.cpp
  Client/Network/Replicator.cpp
  Client/Network/Server.cpp
  Client/Network/Streaming.cpp
  Client/Network/Transport.cpp
  Client/Network/WebSocketRelay.cpp
)
if (NOT WIN32)
  list(REMOVE_ITEM OPENRBX_NETWORK_SOURCES Client/Network/CrashReporter.cpp)
endif()
if (EMSCRIPTEN)
  list(REMOVE_ITEM OPENRBX_NETWORK_SOURCES Client/Network/WebSocketRelay.cpp)
endif()

set(OPENRBX_NETWORK_CLIENT_SOURCES
  Client/Network/Player.cpp
  Client/Network/Players.cpp
  Client/Network/CrashReporter.cpp
  Client/Network/API.cpp
  Client/Network/Client.cpp
  Client/Network/Server.cpp
  Client/Network/BitStream.cpp
  Client/Network/Streaming.cpp
  Client/Network/NetworkSettings.cpp
  Client/Network/Replicator.cpp
  Client/Network/ClientPhysics.cpp
  Client/Network/Transport.cpp
  Client/Network/WebSocketRelay.cpp
)
set(OPENRBX_RBXVIEW_SOURCES
  Client/RbxView/BevelMesh.cpp
  Client/RbxView/BrickMesh.cpp
  Client/RbxView/CylinderMesh.cpp
  Client/RbxView/FileMesh.cpp
  Client/RbxView/HeadMesh.cpp
  Client/RbxView/MaterialFactory.cpp
  Client/RbxView/PBBMesh.cpp
  Client/RbxView/QuadVolume.cpp
  Client/RbxView/SphereMesh.cpp
  Client/RbxView/TorsoMesh.cpp
  Client/RbxView/View.cpp
  Client/RbxView/WedgeMesh.cpp
  Client/RbxView/Part.cpp
)
set(OPENRBX_RBXVIEWNEW_SOURCES
  Client/Rendering/RenderLibNew/BevelMesh.cpp
  Client/Rendering/RenderLibNew/BrickMesh.cpp
  Client/Rendering/RenderLibNew/CylinderMesh.cpp
  Client/Rendering/RenderLibNew/FileMesh.cpp
  Client/Rendering/RenderLibNew/HeadMesh.cpp
  Client/Rendering/RenderLibNew/MaterialFactory.cpp
  Client/Rendering/RenderLibNew/Part.cpp
  Client/Rendering/RenderLibNew/PBBMesh.cpp
  Client/Rendering/RenderLibNew/QuadVolume.cpp
  Client/Rendering/RenderLibNew/SphereMesh.cpp
  Client/Rendering/RenderLibNew/TorsoMesh.cpp
  Client/Rendering/RenderLibNew/View.cpp
  Client/Rendering/RenderLibNew/WedgeMesh.cpp
)
set(OPENRBX_RENDERLIBNEW_SOURCES
  Client/Rendering/RenderLibNew/AggregatingSceneManager.cpp
  Client/Rendering/RenderLibNew/Chunk.cpp
  Client/Rendering/RenderLibNew/Clusterer.cpp
  Client/Rendering/RenderLibNew/EffectSettings.cpp
  Client/Rendering/RenderLibNew/Material.cpp
  Client/Rendering/RenderLibNew/Mesh.cpp
  Client/Rendering/RenderLibNew/OgreBufferStorage.cpp
  Client/Rendering/RenderLibNew/OgreGpuProgram.cpp
  Client/Rendering/RenderLibNew/OgreGpuProgramManager.cpp
  Client/Rendering/RenderLibNew/OgreHardwareBufferManager.cpp
  Client/Rendering/RenderLibNew/OgreHardwareIndexBuffer.cpp
  Client/Rendering/RenderLibNew/OgreHardwarePixelBuffer.cpp
  Client/Rendering/RenderLibNew/OgreHardwareVertexBuffer.cpp
  Client/Rendering/RenderLibNew/OgrePlugin.cpp
  Client/Rendering/RenderLibNew/OgreRenderSystem.cpp
  Client/Rendering/RenderLibNew/OgreRenderWindow.cpp
  Client/Rendering/RenderLibNew/OgreTexture.cpp
  Client/Rendering/RenderLibNew/OgreTextureManager.cpp
  Client/Rendering/RenderLibNew/RenderScene.cpp
  Client/Rendering/RenderLibNew/TextureProxy.cpp
)
set(OPENRBX_RENDERLIB_SOURCES
  Client/Rendering/RenderLib/AggregatingSceneManager.cpp
  Client/Rendering/RenderLib/Chunk.cpp
  Client/Rendering/RenderLib/Clusterer.cpp
  Client/Rendering/RenderLib/EffectSettings.cpp
  Client/Rendering/RenderLib/G3DDraw.cpp
  Client/Rendering/RenderLib/G3DFont.cpp
  Client/Rendering/RenderLib/G3DRenderDevice.cpp
  Client/Rendering/RenderLib/G3DSky.cpp
  Client/Rendering/RenderLib/G3DTexture.cpp
  Client/Rendering/RenderLib/G3DTextureManager.cpp
  Client/Rendering/RenderLib/G3DVAR.cpp
  Client/Rendering/RenderLib/G3DVARArea.cpp
  Client/Rendering/RenderLib/Material.cpp
  Client/Rendering/RenderLib/Mesh.cpp
  Client/Rendering/RenderLib/Profiler.cpp
  Client/Rendering/RenderLib/RenderScene.cpp
  Client/Rendering/RenderLib/RenderStats.cpp
  Client/Rendering/RenderLib/RenderSurface.cpp
  Client/Rendering/RenderLib/TextureProxy.cpp
)
set(OPENRBX_APPDRAW_RBXGFX_SOURCES
  Client/Rendering/AppDraw/AdornRbxGfx.cpp
)
set(OPENRBX_APPDRAW_CLIENT_SOURCES
  Client/Rendering/AppDraw/RbxEntity.cpp
  Client/Rendering/AppDraw/RbxFont.cpp
  Client/Rendering/AppDraw/RbxSceneManager.cpp
  Client/Rendering/AppDraw/RbxSceneNode.cpp
  Client/Rendering/AppDraw/RbxSky.cpp
  Client/Rendering/AppDraw/RbxSubEntity.cpp
  Client/Rendering/AppDraw/TwoDManager.cpp
  Client/Rendering/AppDraw/Quadric.cpp
  Client/Rendering/AppDraw/VisualEngine.cpp
)

set(OPENRBX_APPDRAW_SOURCES
  Client/Rendering/AppDraw/AdornG3D.cpp
  Client/Rendering/AppDraw/Draw.cpp
  Client/Rendering/AppDraw/DrawAdorn.cpp
  Client/Rendering/AppDraw/DrawPrimitives.cpp
  Client/Rendering/AppDraw/HitTest.cpp
  Client/Rendering/AppDraw/Textures.cpp
)

set(OPENRBX_ENGINE_INCLUDE_DIRS
  "${PROJECT_SOURCE_DIR}/Client/App/include"
  "${PROJECT_SOURCE_DIR}/Client/Network/include"
  "${PROJECT_SOURCE_DIR}/Client/RbxView/include"
  "${PROJECT_SOURCE_DIR}/Client/RbxViewBase"
  "${PROJECT_SOURCE_DIR}/Client/Rendering/RenderLib/include"
  "${PROJECT_SOURCE_DIR}/Client/Rendering/Gpu/include"
  "${PROJECT_SOURCE_DIR}/Client/Rendering/AppDraw/include"
  "${PROJECT_SOURCE_DIR}/Client/RbxGraphics/include"
)

set(OPENRBX_3RDPARTY_INCLUDE_DIRS
  "${OPENRBX_G3D_INCLUDE_DIR}"
  "${OPENRBX_3RDPARTY}/luau/VM/include"
  "${OPENRBX_3RDPARTY}/luau/Compiler/include"
  "${OPENRBX_3RDPARTY}/zlib"
)

if (WIN32)
  set(OPENRBX_COMMON_DEFINITIONS
    WIN32
    NDEBUG
    _LIB
    _VC80_UPGRADE=0x0710
    _MBCS
  )
else()
  set(OPENRBX_COMMON_DEFINITIONS
    NDEBUG
    _LIB
    G3D_DEBUG_NOGUI
  )
endif()

set(OPENRBX_ENGINE_LIBRARIES)

function(add_engine_library NAME)
  cmake_parse_arguments(ARGS "" "" "DEFINITIONS;SOURCES" ${ARGN})
  if (NOT ARGS_SOURCES)
    message(STATUS "Engine library '${NAME}' has no sources yet, skipping")
    return()
  endif()
  add_library(${NAME} OBJECT ${ARGS_SOURCES})
  openrbx_compile_defaults(${NAME})
  set_target_properties(${NAME} PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF)
  target_compile_definitions(${NAME} PRIVATE ${OPENRBX_COMMON_DEFINITIONS} ${ARGS_DEFINITIONS})
  target_include_directories(${NAME} PRIVATE ${OPENRBX_ENGINE_INCLUDE_DIRS} ${OPENRBX_3RDPARTY_INCLUDE_DIRS})
  if (MSVC)
    target_compile_options(${NAME} PRIVATE /EHsc)
  endif()
  set(OPENRBX_ENGINE_LIBRARIES ${OPENRBX_ENGINE_LIBRARIES} ${NAME} PARENT_SCOPE)
endfunction()

add_engine_library(app
  DEFINITIONS _CRT_SECURE_NO_WARNINGS _RELEASE
  SOURCES ${OPENRBX_APP_SOURCES}
)

if (TARGET app)
  target_include_directories(app PRIVATE "${OPENRBX_3RDPARTY}/dr_libs")
  if (EMSCRIPTEN)
    target_link_libraries(app PRIVATE OpenAL::OpenAL openmpt stb_vorbis MbedTLS::tfpsacrypto)
  else()
    target_link_libraries(app PRIVATE OpenAL::OpenAL openmpt stb_vorbis CURL::libcurl MbedTLS::tfpsacrypto cacert)
  endif()
  target_link_libraries(app PUBLIC luau)
endif()

add_engine_library(network
  SOURCES ${OPENRBX_NETWORK_SOURCES}
)
target_link_libraries(network PUBLIC enet)
target_include_directories(network PRIVATE "${OPENRBX_3RDPARTY}/cpp-httplib")
target_compile_definitions(network PRIVATE CPPHTTPLIB_WEBSOCKET_MAX_PAYLOAD_LENGTH=4096)

if (WIN32)
  add_engine_library(network_client
    SOURCES ${OPENRBX_NETWORK_CLIENT_SOURCES}
  )
  target_link_libraries(network_client PUBLIC enet)
  target_include_directories(network_client PRIVATE "${OPENRBX_3RDPARTY}/cpp-httplib")
  target_compile_definitions(network_client PRIVATE CPPHTTPLIB_WEBSOCKET_MAX_PAYLOAD_LENGTH=4096)
  list(REMOVE_ITEM OPENRBX_ENGINE_LIBRARIES network_client)
endif()

add_engine_library(rbxview
  DEFINITIONS _RELEASE
  SOURCES ${OPENRBX_RBXVIEW_SOURCES}
)

add_engine_library(appdraw
  DEFINITIONS _RELEASE
  SOURCES ${OPENRBX_APPDRAW_SOURCES}
)

add_engine_library(renderlib
  SOURCES ${OPENRBX_RENDERLIB_SOURCES}
)
target_link_libraries(renderlib PRIVATE cpuinfo SDL3::SDL3-static)

set(OPENRBX_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${OPENRBX_GENERATED_DIR}/shaders")

if (EMSCRIPTEN)
  set(OPENRBX_SHADER_TARGET -target wgsl -DWGSL)
else()
  set(OPENRBX_SHADER_TARGET -target spirv -profile spirv_1_3 -capability spvImageQuery -O0)
endif()

function(add_shader TARGET SOURCE STAGE ENTRY)
  set(output "${OPENRBX_GENERATED_DIR}/shaders/${ENTRY}.h")
  add_custom_command(
    OUTPUT "${output}"
    COMMAND "${OPENRBX_SLANGC}" "${PROJECT_SOURCE_DIR}/${SOURCE}" -I "${PROJECT_SOURCE_DIR}/Client/Rendering/RenderLib/shaders"
            ${OPENRBX_SHADER_TARGET}
            -matrix-layout-row-major -entry ${ENTRY} -stage ${STAGE} -source-embed-style u32
            -source-embed-name ${ENTRY} -depfile "${output}.d" -o "${output}"
    DEPENDS "${PROJECT_SOURCE_DIR}/${SOURCE}" "${OPENRBX_SLANGC}"
    DEPFILE "${output}.d"
    VERBATIM
  )
  target_sources(${TARGET} PRIVATE "${output}")
  target_include_directories(${TARGET} PRIVATE "${OPENRBX_GENERATED_DIR}")
endfunction()

add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang vertex vertexImmediate)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang vertex vertexLit)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang vertex vertexVolume)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang vertex vertexLine)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang fragment fragmentModulate)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang fragment fragmentReflect)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DRenderDevice.slang fragment fragmentLine)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DSky.slang vertex vertexSkyBox)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DSky.slang fragment fragmentSkyBox)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DSky.slang vertex vertexStar)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DSky.slang fragment fragmentStar)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DLensFlare.slang vertex vertexFlare)
add_shader(renderlib Client/Rendering/RenderLib/shaders/G3DLensFlareMultisample.slang vertex vertexFlareMultisample)

if (EMSCRIPTEN)
  add_library(gpu STATIC Client/Rendering/Gpu/WebGpu/WebGpuDevice.cpp)
  target_compile_options(gpu PUBLIC --use-port=emdawnwebgpu)
  target_link_options(gpu PUBLIC --use-port=emdawnwebgpu)
else()
  add_library(gpu STATIC
    Client/Rendering/Gpu/Vulkan/VulkanDevice.cpp
    Client/Rendering/Gpu/Vulkan/VulkanMemory.cpp
  )
  target_compile_definitions(gpu PRIVATE VMA_STATIC_VULKAN_FUNCTIONS=0 VMA_DYNAMIC_VULKAN_FUNCTIONS=1)
  target_link_libraries(gpu PRIVATE volk vma)
endif()
openrbx_compile_defaults(gpu)
set_target_properties(gpu PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF)
target_include_directories(gpu
  PUBLIC "${PROJECT_SOURCE_DIR}/Client/Rendering/Gpu/include"
  PRIVATE "${PROJECT_SOURCE_DIR}/Client/Rendering/Gpu"
)

add_library(platform STATIC
  Client/Platform/Video.cpp
  Client/Platform/Window.cpp
)
openrbx_compile_defaults(platform)
set_target_properties(platform PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF)
target_include_directories(platform PUBLIC "${PROJECT_SOURCE_DIR}/Client/Platform/include")
target_link_libraries(platform PUBLIC gpu PRIVATE SDL3::SDL3-static)
if (EMSCRIPTEN)
  target_link_options(platform INTERFACE "--js-library=${PROJECT_SOURCE_DIR}/Client/Platform/Window.js")
endif()

if (NOT EMSCRIPTEN)
  add_library(gpu_lavapipe STATIC Client/Rendering/Gpu/Vulkan/Lavapipe.cpp)
  openrbx_compile_defaults(gpu_lavapipe)
  set_target_properties(gpu_lavapipe PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF)
  target_link_libraries(gpu_lavapipe PUBLIC gpu PRIVATE vulkan_headers lavapipe)

  add_executable(webservice
    WebService/ThumbnailGenerator.cpp
    WebService/WebService.cpp
  )
  openrbx_compile_defaults(webservice)
  set_target_properties(webservice PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF OUTPUT_NAME "WebService")
  target_compile_definitions(webservice PRIVATE ${OPENRBX_COMMON_DEFINITIONS} CPPHTTPLIB_WEBSOCKET_MAX_PAYLOAD_LENGTH=4096)

  target_include_directories(webservice PRIVATE
    "${PROJECT_SOURCE_DIR}/WebService"
    ${OPENRBX_ENGINE_INCLUDE_DIRS}
    ${OPENRBX_3RDPARTY_INCLUDE_DIRS}
    "${OPENRBX_3RDPARTY}/cpp-httplib"
    "${OPENRBX_3RDPARTY}/nlohmann-json/include"
  )

  target_link_libraries(webservice PRIVATE
    ${OPENRBX_ENGINE_LIBRARIES}
    gpu_lavapipe
    glg3d_lighting
    graphics3d
    OpenAL::OpenAL
    openmpt
    stb_vorbis
    CURL::libcurl
  )
  add_dependencies(webservice runtime_files)
  add_custom_command(TARGET webservice POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:lavapipe>" "$<TARGET_FILE_DIR:webservice>"
  )

  if (WIN32)
    target_sources(webservice PRIVATE WebService/WebService.rc)
    target_link_libraries(webservice PRIVATE
      advapi32
      dbghelp
      gdi32
      ole32
      setupapi
      shell32
      shlwapi
      user32
      version
      ws2_32
    )
  else()
    target_link_libraries(webservice PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    set_target_properties(webservice PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
  endif()

  if (MSVC)
    target_link_options(webservice PRIVATE "-MAP:$<TARGET_FILE_DIR:webservice>/$<TARGET_FILE_BASE_NAME:webservice>.map" "/OPT:REF,ICF")
    foreach(lib zlib.lib G3D.lib G3D-debug.lib GLG3D.lib GLG3D-debug.lib glut32.lib)
      target_link_options(webservice PRIVATE "/NODEFAULTLIB:${lib}")
    endforeach()
    set_property(TARGET webservice PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  endif()
endif()

find_program(CLANGFORMAT_BIN NAMES clang-format)
if (EXISTS "${CLANGFORMAT_BIN}")
  execute_process(COMMAND "${CLANGFORMAT_BIN}" --version
    OUTPUT_VARIABLE "CLANGFORMAT_VERSION_OUTPUT"
    RESULT_VARIABLE "CLANGFORMAT_RESULT"
  )
  if (CLANGFORMAT_RESULT EQUAL 0 AND CLANGFORMAT_VERSION_OUTPUT MATCHES "version ([0-9\\.]+)")
    set(CLANGFORMAT_VERSION "${CMAKE_MATCH_1}")
    set(CLANGFORMAT_VERSION_REQUIRED "17.0")
    message(DEBUG "Found clang-format version ${CLANGFORMAT_VERSION} (needs ${CLANGFORMAT_VERSION_REQUIRED}")
    if (CLANGFORMAT_VERSION VERSION_GREATER_EQUAL "${CLANGFORMAT_VERSION_REQUIRED}")
      file(GLOB_RECURSE openrbx_sources CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/WebService/*.cpp"
        "${PROJECT_SOURCE_DIR}/WebService/*.h"
        "${PROJECT_SOURCE_DIR}/Client/*.cpp"
        "${PROJECT_SOURCE_DIR}/Client/*.h"
      )
      string(REPLACE ";" "\n" openrbx_sources_lines "${openrbx_sources}")
      file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/openrbx_sources.txt" "${openrbx_sources_lines}\n")
      add_custom_target(clang-format ${CLANGFORMAT_BIN} -i "--files=${CMAKE_CURRENT_BINARY_DIR}/openrbx_sources.txt")
    endif()
  endif()
endif()

add_engine_library(appdraw_rbxgfx
  DEFINITIONS _RELEASE
  SOURCES ${OPENRBX_APPDRAW_RBXGFX_SOURCES}
)

add_engine_library(appdraw_client
  DEFINITIONS _RELEASE
  SOURCES ${OPENRBX_APPDRAW_CLIENT_SOURCES}
)

set(OPENRBX_RENDERLIBNEW_INCLUDE_DIRS
  "${PROJECT_SOURCE_DIR}/Client/Rendering/RenderLibNew"
  "${PROJECT_SOURCE_DIR}/Client/Rendering/RenderLibNew/include"
)

add_engine_library(rbxviewnew
  DEFINITIONS _RELEASE
  SOURCES ${OPENRBX_RBXVIEWNEW_SOURCES}
)

add_engine_library(renderlibnew
  SOURCES ${OPENRBX_RENDERLIBNEW_SOURCES}
)
target_link_libraries(renderlibnew PRIVATE SDL3::SDL3-static)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreRenderSystem.slang vertex vertexFixedFunction)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreRenderSystem.slang fragment fragmentFixedFunction)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreGpuProgram.slang vertex vertexShadowExtrudePointLight)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreGpuProgram.slang vertex vertexShadowExtrudeDirLight)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreGpuProgram.slang vertex vertexShadowExtrudePointLightFinite)
add_shader(renderlibnew Client/Rendering/RenderLibNew/shaders/OgreGpuProgram.slang vertex vertexShadowExtrudeDirLightFinite)

list(REMOVE_ITEM OPENRBX_ENGINE_LIBRARIES rbxviewnew renderlibnew appdraw_rbxgfx appdraw_client)
foreach(lib rbxviewnew renderlibnew appdraw_rbxgfx appdraw_client)
  if (TARGET ${lib})
    target_include_directories(${lib} PRIVATE ${OPENRBX_RENDERLIBNEW_INCLUDE_DIRS} "${PROJECT_SOURCE_DIR}/Client/Rendering/OgreSDK/include")
  endif()
endforeach()

set(OPENRBX_OGRE "${PROJECT_SOURCE_DIR}/Client/Rendering/OgreSDK")

set(OPENRBX_CLIENT_ENGINE_LIBRARIES)
foreach(lib rbxview renderlib rbxviewnew renderlibnew network_client app appdraw_rbxgfx appdraw appdraw_client)
  if (TARGET ${lib})
    list(APPEND OPENRBX_CLIENT_ENGINE_LIBRARIES ${lib})
  endif()
endforeach()


add_library(common OBJECT
  Client/Common/App.cpp
  Client/Common/AppSettings.cpp
  Client/Common/AuthenticationNegotiator.cpp
  Client/Common/BrowserViewExternal.cpp
  Client/Common/ChatEnter.cpp
  Client/Common/CommandLineInfo.cpp
  Client/Common/Content.cpp
  Client/Common/ErrorUploader.cpp
  Client/Common/External.cpp
  Client/Common/FactoryRegistration.cpp
  Client/Common/LogManager.cpp
  Client/Common/RenderSettings.cpp
  Client/Common/RobloxWnd.cpp
  Client/Common/UserInput.cpp
  Client/Common/UserInputUtil.cpp
  Client/Common/VersionInfo.cpp
  Client/Common/WebBrowser.cpp
  Client/Common/Workspace.cpp
)
openrbx_compile_defaults(common)
set_target_properties(common PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF)
target_compile_definitions(common PRIVATE ${OPENRBX_COMMON_DEFINITIONS})
if (WIN32)
  target_compile_options(common PRIVATE /permissive)
  target_compile_definitions(common PRIVATE "_WINSOCKAPI_=")
endif()
target_include_directories(common PUBLIC
  "${PROJECT_SOURCE_DIR}/Client/Common"
  "${OPENRBX_3RDPARTY}/nlohmann-json/include"
)
target_include_directories(common PRIVATE
  ${OPENRBX_ENGINE_INCLUDE_DIRS}
  ${OPENRBX_RENDERLIBNEW_INCLUDE_DIRS}
  ${OPENRBX_3RDPARTY_INCLUDE_DIRS}
  "${OPENRBX_OGRE}/include"
  "${OPENRBX_3RDPARTY}/webview/core/include"
)
if (WIN32)
  target_include_directories(common PRIVATE "${OPENRBX_3RDPARTY}/webview2/include")
  target_link_libraries(common PRIVATE platform SDL3::SDL3-static)
elseif (EMSCRIPTEN)
  target_link_libraries(common PRIVATE platform SDL3::SDL3-static)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(OPENRBX_WEBKIT REQUIRED IMPORTED_TARGET gtk+-3.0 webkit2gtk-4.1)
  target_link_libraries(common PRIVATE platform SDL3::SDL3-static PkgConfig::OPENRBX_WEBKIT)
endif()

add_executable(player WIN32
  Client/Player/BrowserView.cpp
  Client/Player/ChatPrompt.cpp
  Client/Player/HtmlDialog.cpp
  Client/Player/HtmlView.cpp
  Client/Player/MultiPlayerPane.cpp
  Client/Player/Profile.cpp
  Client/Player/Roblox.cpp
  Client/Player/RobloxDoc.cpp
  Client/Player/RobloxView.cpp
  Client/Player/UrlProtocol.cpp
  Client/Player/WebToolbox.cpp
)
if (WIN32)
  target_sources(player PRIVATE Client/Player/Player.rc)
else()
  set(OPENRBX_PLAYER_ICON "${PROJECT_SOURCE_DIR}/Client/Player/res/player.png")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${OPENRBX_PLAYER_ICON}")
  file(READ "${OPENRBX_PLAYER_ICON}" OPENRBX_PLAYER_ICON_HEX HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," OPENRBX_PLAYER_ICON_HEX "${OPENRBX_PLAYER_ICON_HEX}")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/player/PlayerIcon.inc" "${OPENRBX_PLAYER_ICON_HEX}\n")
  target_include_directories(player PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/player")
endif()
openrbx_compile_defaults(player)
set_target_properties(player PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF OUTPUT_NAME "Ventus")
target_compile_definitions(player PRIVATE ${OPENRBX_COMMON_DEFINITIONS})
if (WIN32)
  target_compile_options(player PRIVATE /permissive)
  target_compile_definitions(player PRIVATE "_WINSOCKAPI_=")
else()
  set_target_properties(player PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN;$ORIGIN/lib")
endif()
target_include_directories(player PRIVATE
  "${PROJECT_SOURCE_DIR}/Client/Player"
  ${OPENRBX_ENGINE_INCLUDE_DIRS}
  ${OPENRBX_RENDERLIBNEW_INCLUDE_DIRS}
  ${OPENRBX_3RDPARTY_INCLUDE_DIRS}
  "${OPENRBX_OGRE}/include"
)
add_dependencies(player runtime_files)
if (WIN32)
  target_link_libraries(player PRIVATE
    common
    platform
    SDL3::SDL3-static
    rgmain
    ${OPENRBX_CLIENT_ENGINE_LIBRARIES}
    graphics3d
    glg3d_lighting
    OpenAL::OpenAL
    openmpt
    stb_vorbis
    CURL::libcurl
    advapi32
    dbghelp
    gdi32
    iphlpapi
    ole32
    oleaut32
    setupapi
    shell32
    shlwapi
    user32
    version
    winmm
    ws2_32
  )
  target_link_options(player PRIVATE "/FIXED:NO" "/MANIFEST:NO" "/OPT:REF,ICF" "/HIGHENTROPYVA:NO" "/SUBSYSTEM:WINDOWS,5.02")
  foreach(lib zlib.lib G3D.lib G3D-debug.lib GLG3D.lib GLG3D-debug.lib glut32.lib)
    target_link_options(player PRIVATE "/NODEFAULTLIB:${lib}")
  endforeach()
  set_property(TARGET player PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
elseif (EMSCRIPTEN)
  target_link_libraries(player PRIVATE
    common
    platform
    SDL3::SDL3-static
    rgmain
    rgpar
    ${OPENRBX_CLIENT_ENGINE_LIBRARIES}
    network
    glg3d_lighting
    graphics3d
    OpenAL::OpenAL
    openmpt
    stb_vorbis
    Threads::Threads
  )
  target_link_options(player PRIVATE
    -sFETCH
    -sPROXY_TO_PTHREAD
    -sALLOW_MEMORY_GROWTH
    -sMAXIMUM_MEMORY=4294967296
    -sOFFSCREENCANVAS_SUPPORT=1
    "-sOFFSCREENCANVASES_TO_PTHREAD=#canvas"
    -sEXIT_RUNTIME=1
    -sHTML5_SUPPORT_DEFERRING_USER_SENSITIVE_REQUESTS=0
    "--js-library=${PROJECT_SOURCE_DIR}/Client/Common/WebBrowser.js"
    "--shell-file=${PROJECT_SOURCE_DIR}/Client/Player/web/shell.html"
  )
  set_target_properties(player PROPERTIES SUFFIX ".html")
  set(OPENRBX_WEB_CONTENT "" CACHE PATH "Content folder packaged with the web Player")
  target_link_options(player PRIVATE "SHELL:--preload-file \"${PROJECT_BINARY_DIR}/AppSettings.xml@/AppSettings.xml\"")
  if (OPENRBX_WEB_CONTENT)
    target_link_options(player PRIVATE "SHELL:--preload-file \"${OPENRBX_WEB_CONTENT}@/content\"")
  endif()
  add_custom_command(
    OUTPUT "${PROJECT_BINARY_DIR}/OpenRBXPlayerService.js"
    COMMAND "${CMAKE_COMMAND}" -E copy
            "${PROJECT_SOURCE_DIR}/Client/Player/web/service.js"
            "${PROJECT_BINARY_DIR}/OpenRBXPlayerService.js"
    DEPENDS "${PROJECT_SOURCE_DIR}/Client/Player/web/service.js"
    VERBATIM
  )
  target_sources(player PRIVATE "${PROJECT_BINARY_DIR}/OpenRBXPlayerService.js")
  set_property(TARGET player APPEND PROPERTY LINK_DEPENDS
    "${PROJECT_SOURCE_DIR}/Client/Common/WebBrowser.js"
    "${PROJECT_SOURCE_DIR}/Client/Platform/Window.js"
    "${PROJECT_SOURCE_DIR}/Client/Player/web/shell.html"
  )
else()
  string(REPLACE ";" "," OPENRBX_PLAYER_LINK_GROUP "${OPENRBX_CLIENT_ENGINE_LIBRARIES}")
  add_dependencies(player rgpar)
  target_link_libraries(player PRIVATE
    common
    PkgConfig::OPENRBX_WEBKIT
    platform
    SDL3::SDL3-static
    rgmain
    "$<LINK_GROUP:RESCAN,${OPENRBX_PLAYER_LINK_GROUP},network>"
    glg3d_lighting
    graphics3d
    OpenAL::OpenAL
    openmpt
    stb_vorbis
    CURL::libcurl
    X11::X11
    Threads::Threads
    ${CMAKE_DL_LIBS}
  )
endif()

if (NOT EMSCRIPTEN)
  file(GLOB OPENRBX_STUDIO_QT_RESOURCES
    "${PROJECT_SOURCE_DIR}/Client/Studio/res/*.bmp"
    "${PROJECT_SOURCE_DIR}/Client/Studio/res/*.cur"
    "${PROJECT_SOURCE_DIR}/Client/Studio/res/*.htm"
    "${PROJECT_SOURCE_DIR}/Client/Studio/res/*.ico"
    "${PROJECT_SOURCE_DIR}/Client/Studio/res/*.png"
  )

  add_executable(studio WIN32
    Client/Studio/AboutRobloxDialog.cpp
    Client/Studio/ActiveDocView.cpp
    Client/Studio/AnimationData.cpp
    Client/Studio/AnimationEditorPane.cpp
    Client/Studio/BrowserView.cpp
    Client/Studio/ChatPrompt.cpp
    Client/Studio/ChildFrm.cpp
    Client/Studio/ClipboardVerbs.cpp
    Client/Studio/ColorSelector.cpp
    Client/Studio/Command.cpp
    Client/Studio/CommandLineComboBox.cpp
    Client/Studio/CustomizeSheet.cpp
    Client/Studio/Dialog.cpp
    Client/Studio/DisplayMode.cpp
    Client/Studio/DocView.cpp
    Client/Studio/ExplorerPane.cpp
    Client/Studio/FileDialog.cpp
    Client/Studio/HtmlDialog.cpp
    Client/Studio/HtmlView.cpp
    Client/Studio/HtmlWindow.cpp
    Client/Studio/BrowserScrollBar.cpp
    Client/Studio/ImageManager.cpp
    Client/Studio/InsertObjectDialog.cpp
    Client/Studio/InstanceExplorer.cpp
    Client/Studio/LayoutImport.cpp
    Client/Studio/MainFrm.cpp
    Client/Studio/MultiPlayerPane.cpp
    Client/Studio/NullDoc.cpp
    Client/Studio/PaneCaption.cpp
    Client/Studio/PopupToolBar.cpp
    Client/Studio/ObjectBrowser.cpp
    Client/Studio/Printing.cpp
    Client/Studio/Profile.cpp
    Client/Studio/PropertySheet.cpp
    Client/Studio/PropGrid.cpp
    Client/Studio/Resources.cpp
    Client/Studio/Roblox.cpp
    Client/Studio/RobloxDoc.cpp
    Client/Studio/RobloxReportView.cpp
    Client/Studio/RobloxTreeCtrl.cpp
    Client/Studio/RobloxView.cpp
    Client/Studio/RobloxWndHost.cpp
    Client/Studio/ScintillaCtrl.cpp
    Client/Studio/ScintillaDocView.cpp
    Client/Studio/ScriptDoc.cpp
    Client/Studio/SelectionCaption.cpp
    Client/Studio/SelectionTreeCtrl.cpp
    Client/Studio/NativeWindow.cpp
    Client/Studio/ReportControl.cpp
    Client/Studio/SettingsDialog.cpp
    Client/Studio/SplitterPane.cpp
    Client/Studio/SystemColorDialog.cpp
    Client/Studio/SystemMessageBox.cpp
    Client/Studio/TearOffGripper.cpp
    Client/Studio/ImageEditorDialog.cpp
    Client/Studio/MenuEditItem.cpp
    Client/Studio/MenuIconGrid.cpp
    Client/Studio/MenuExpandButton.cpp
    Client/Studio/TreeWidget.cpp
    Client/Studio/StandardOutputView.cpp
    Client/Studio/StatusBar.cpp
    Client/Studio/VerbBinder.cpp
    Client/Studio/WebToolbox.cpp
    Client/Studio/WhidbeyStyle.cpp
    Client/Studio/WorkspaceTabButtons.cpp
    Client/Studio/LDraw2RobloxColorMap.cpp
    Client/Studio/LDraw2RobloxMapRoot.cpp
    Client/Studio/LDraw2RobloxPartMap.cpp
    Client/Studio/LDrawCommand.cpp
    Client/Studio/LDrawParser.cpp
    Client/Studio/LuaFunction.cpp
    Client/Studio/LuaWriter.cpp
    Client/Studio/ReflectionMetadata.cpp
  )
  if (WIN32)
    target_sources(studio PRIVATE Client/Studio/PreviewView.cpp Client/Studio/Roblox.rc)
  endif()
  qt_add_resources(studio "studio_resources" PREFIX "/" BASE "${PROJECT_SOURCE_DIR}/Client/Studio" FILES ${OPENRBX_STUDIO_QT_RESOURCES})
  openrbx_compile_defaults(studio)
  qt_disable_unicode_defines(studio)
  set_target_properties(studio PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES OFF OUTPUT_NAME "VentusStudio")
  target_compile_definitions(studio PRIVATE ${OPENRBX_COMMON_DEFINITIONS} QT_NO_KEYWORDS)
  if (WIN32)
    target_compile_options(studio PRIVATE /permissive)
    target_compile_definitions(studio PRIVATE "_WINSOCKAPI_=")
  else()
    set_target_properties(studio PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN;$ORIGIN/lib")
  endif()
  target_include_directories(studio PRIVATE
    "${PROJECT_SOURCE_DIR}/Client/Studio"
    ${OPENRBX_ENGINE_INCLUDE_DIRS}
    ${OPENRBX_RENDERLIBNEW_INCLUDE_DIRS}
    ${OPENRBX_3RDPARTY_INCLUDE_DIRS}
    "${OPENRBX_OGRE}/include"
  )
  add_dependencies(studio runtime_files)
  if (NOT WIN32)
    string(REPLACE ";" "," OPENRBX_CLIENT_LINK_GROUP "${OPENRBX_CLIENT_ENGINE_LIBRARIES}")
    find_package(Qt6 REQUIRED COMPONENTS XcbQpaPrivate PrintSupport)
    add_dependencies(studio rgpar)
    target_link_libraries(studio PRIVATE
      common
      PkgConfig::OPENRBX_WEBKIT
      Qt6::Widgets
      Qt6::PrintSupport
      scintilla
      platform
      SDL3::SDL3-static
      rgmain
      "$<LINK_GROUP:RESCAN,${OPENRBX_CLIENT_LINK_GROUP},network>"
      glg3d_lighting
      graphics3d
      OpenAL::OpenAL
      openmpt
      stb_vorbis
      CURL::libcurl
      X11::X11
      X11::Xrandr
      Threads::Threads
      ${CMAKE_DL_LIBS}
    )
    add_custom_command(TARGET studio POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/lib"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_SONAME_FILE:Qt6::Core>"
              "$<TARGET_SONAME_FILE:Qt6::Gui>" "$<TARGET_SONAME_FILE:Qt6::Widgets>"
              "$<TARGET_SONAME_FILE:Qt6::Core5Compat>" "$<TARGET_SONAME_FILE:Qt6::XcbQpaPrivate>"
              "$<TARGET_SONAME_FILE:Qt6::PrintSupport>" "$<TARGET_FILE_DIR:studio>/lib"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/plugins/platforms"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QXcbIntegrationPlugin>"
              "$<TARGET_FILE_DIR:studio>/plugins/platforms"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/plugins/printsupport"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QCupsPrinterSupportPlugin>"
              "$<TARGET_FILE_DIR:studio>/plugins/printsupport"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/plugins/imageformats"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QICOPlugin>"
              "$<TARGET_FILE_DIR:studio>/plugins/imageformats"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/plugins/platforminputcontexts"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QComposePlatformInputContextPlugin>"
              "$<TARGET_FILE_DIR:studio>/plugins/platforminputcontexts"
    )
    return()
  endif()
  target_link_libraries(studio PRIVATE
    common
    Qt6::Widgets
    scintilla
    platform
    SDL3::SDL3-static
    rgmain
    ${OPENRBX_CLIENT_ENGINE_LIBRARIES}
    graphics3d
    glg3d_lighting
    OpenAL::OpenAL
    openmpt
    stb_vorbis
    CURL::libcurl
    advapi32
    dbghelp
    gdi32
    iphlpapi
    ole32
    oleaut32
    setupapi
    shell32
    shlwapi
    user32
    version
    winmm
    ws2_32
  )
  target_link_options(studio PRIVATE "-MAP:$<TARGET_FILE_DIR:studio>/$<TARGET_FILE_BASE_NAME:studio>.map" "/FIXED:NO" "/MANIFEST:NO" "/OPT:REF,ICF" "/HIGHENTROPYVA:NO" "/SUBSYSTEM:WINDOWS,5.02")
  foreach(lib zlib.lib G3D.lib G3D-debug.lib GLG3D.lib GLG3D-debug.lib glut32.lib)
    target_link_options(studio PRIVATE "/NODEFAULTLIB:${lib}")
  endforeach()
  set_property(TARGET studio PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
  add_custom_command(TARGET studio POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::Core>" "$<TARGET_FILE:Qt6::Gui>"
            "$<TARGET_FILE:Qt6::Widgets>" "$<TARGET_FILE:Qt6::Core5Compat>" "$<TARGET_FILE_DIR:studio>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/platforms"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
            "$<TARGET_FILE_DIR:studio>/platforms"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/imageformats"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QICOPlugin>"
            "$<TARGET_FILE_DIR:studio>/imageformats"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:studio>/styles"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QModernWindowsStylePlugin>"
            "$<TARGET_FILE_DIR:studio>/styles"
  )
endif()

if(WIN32)
  add_executable(installer WIN32
    Client/Installer/Installer.cpp
    Client/Installer/Installer.rc
  )
  set_target_properties(installer PROPERTIES
    CXX_STANDARD 23
    CXX_SCAN_FOR_MODULES OFF
    OUTPUT_NAME "VentusManager"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
  )
  target_include_directories(installer PRIVATE
    "${PROJECT_SOURCE_DIR}/3rdparty/nlohmann-json/include"
  )
  target_compile_definitions(installer PRIVATE UNICODE _UNICODE)
  target_link_libraries(installer PRIVATE winhttp bcrypt ole32 shell32 comctl32 uuid)
  target_link_options(installer PRIVATE "/MANIFEST:NO" "/OPT:REF,ICF")
endif()
