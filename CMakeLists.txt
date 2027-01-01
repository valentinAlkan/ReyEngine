cmake_minimum_required(VERSION 3.16)
project(ReyEngine VERSION 0.1)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Component options
#option(REY_ENABLE_NETWORK "Enable the Network component" ON)
option(REY_ENABLE_YAML "Enable YAML support" OFF)
option(REY_ENABLE_LUA "Enable LUA support" OFF)
option(REY_ENABLE_TIMESPEC_OPERATORS "Enable timespec operators" ON)
option(REY_ENABLE_TESTS "Enable engine tests" OFF)
option(REY_ENABLE_NATIVE_THEME "Build the themes that draw widgets with the OS's own theme engine (Windows: UxTheme)" ON)
option(REY_ENABLE_UNIT_TESTS "Build the engine's headless unit tests (run with ctest)" OFF)


# Disable third-party install generation to avoid collision with custom install targets
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

# Ensure pthread is linked statically
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

function(copy_file SOURCE_PATH DESTINATION_PATH)
    # Determine the absolute source path
    if(IS_ABSOLUTE "${SOURCE_PATH}")
        set(ABS_SOURCE_PATH "${SOURCE_PATH}")
    else()
        set(ABS_SOURCE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/${SOURCE_PATH}")
    endif()

    # Get just the filename for the final path
    get_filename_component(FILENAME "${SOURCE_PATH}" NAME)

    # Set destination in build directory
    if(DESTINATION_PATH AND NOT DESTINATION_PATH STREQUAL "")
        string(REGEX REPLACE "^/+" "" CLEAN_DEST "${DESTINATION_PATH}")
        string(REGEX REPLACE "/+$" "" CLEAN_DEST "${CLEAN_DEST}")
        set(DEST_DIR "${CMAKE_BINARY_DIR}/${CLEAN_DEST}")
    else()
        set(DEST_DIR "${CMAKE_BINARY_DIR}")
    endif()

    set(FINAL_PATH "${DEST_DIR}/${FILENAME}")

    message(STATUS "Copying '${ABS_SOURCE_PATH}' to '${FINAL_PATH}'")

    # Use configure_file which tracks changes
    configure_file("${ABS_SOURCE_PATH}" "${FINAL_PATH}" COPYONLY)
endfunction()

# include built-in raylib
add_subdirectory(src/thirdParty/raylib)

# set up yaml-cpp
if(REY_ENABLE_YAML)
    include(FetchContent)
    FetchContent_Declare(
            yaml-cpp
            GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
            GIT_TAG 0.8.0
    )
    # turn off yaml build targets
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)

    FetchContent_GetProperties(yaml-cpp)
    if (NOT yaml-cpp_POPULATED)
        FetchContent_Populate(yaml-cpp)

        # Patch yaml-cpp's CMakeLists.txt to fix cmake_minimum_required version
        file(READ "${yaml-cpp_SOURCE_DIR}/CMakeLists.txt" YAML_CMAKE_CONTENT)
        string(REGEX REPLACE "cmake_minimum_required\\(VERSION [0-9.]+\\)" "cmake_minimum_required(VERSION 3.5)" YAML_CMAKE_CONTENT "${YAML_CMAKE_CONTENT}")
        file(WRITE "${yaml-cpp_SOURCE_DIR}/CMakeLists.txt" "${YAML_CMAKE_CONTENT}")

        add_subdirectory(${yaml-cpp_SOURCE_DIR} ${yaml-cpp_BINARY_DIR})
    endif()

    set(YAML_AVAILABLE TRUE)
endif()

#####################################################################################

set(CUSTOM_SOURCES
        test/TestWidgets.cpp
        test/TextureTestWidget.hpp
        test/RootWidget.hpp
)

add_library(ReyEngineComponentLogger STATIC src/components/Logger.cpp)
target_include_directories(ReyEngineComponentLogger PUBLIC src/components)

add_library(ReyEngineComponentStringTools STATIC src/components/StringTools.cpp)
target_include_directories(ReyEngineComponentStringTools PUBLIC src/components)

add_library(ReyEngineComponentFilesystem STATIC src/components/FileSystem.cpp src/components/Platform.cpp)
target_include_directories(ReyEngineComponentFilesystem PUBLIC src/components)
target_link_libraries(ReyEngineComponentFilesystem PUBLIC ReyEngineComponentStringTools)

if(REY_ENABLE_YAML)
    # a YAML document read as its leaves, by path (see Yaml.h)
    add_library(ReyEngineComponentYaml STATIC src/components/Yaml.cpp)
    target_include_directories(ReyEngineComponentYaml PUBLIC src/components)
    target_link_libraries(ReyEngineComponentYaml PUBLIC yaml-cpp::yaml-cpp)
endif()

add_library(ReyEngineComponentArgParse STATIC src/components/ArgParse.cpp)
target_include_directories(ReyEngineComponentArgParse PUBLIC src/components)
target_link_libraries(ReyEngineComponentArgParse PUBLIC ReyEngineComponentStringTools ReyEngineComponentLogger ReyEngineComponentFilesystem)

# the 3D maths types (Vec3, Pos3, Size3, Box, Ray3D): header only, and nothing of raylib (see ReyMath3D.h)
add_library(ReyEngineMath3D INTERFACE)
target_include_directories(ReyEngineMath3D INTERFACE src/math src/components)
target_link_libraries(ReyEngineMath3D INTERFACE ReyEngineComponentStringTools)
target_compile_features(ReyEngineMath3D INTERFACE cxx_std_23)

# Deterministic maths (see src/dmath/DMath.h): sin, cos, atan, atan2 and hypot that give the same bits on every
# platform, for anything a replay or a network game must play out the same. CORE-MATH's correctly rounded functions (MIT
# licence), with their fused multiply-adds pointed at our own exact ones rather than the C library's (see
# src/dmath/builtins.h). No contraction into hardware FMA, in them or in what uses them: a*b+c must be rounded twice
# everywhere, or not at all everywhere. From fob.
set(REY_DMATH_CORE_MATH
    src/dmath/core-math/sinf.c
    src/dmath/core-math/cosf.c
    src/dmath/core-math/atanf.c
    src/dmath/core-math/atan2f.c
    src/dmath/core-math/hypotf.c
)
add_library(ReyEngineDMath STATIC ${REY_DMATH_CORE_MATH} src/dmath/support.c)
set_target_properties(ReyEngineDMath PROPERTIES C_STANDARD 11)
target_include_directories(ReyEngineDMath PUBLIC src/dmath)
target_compile_options(ReyEngineDMath PRIVATE -ffp-contract=off -fno-fast-math)
set_source_files_properties(${REY_DMATH_CORE_MATH} PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/src/dmath/builtins.h")

# Scripts for a simulation, in Lua (see src/script/Script.h). Lua's own sources are built as C++, so its errors unwind as
# exceptions, and with LuaSetup.h before each, so nothing in it differs from run to run. Only the parts scripts are given:
# no files, system, debug or loading of other code.
set(REY_LUA_SOURCES lapi lauxlib lbaselib lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate
    lstring lstrlib ltable ltablib ltm lundump lvm lzio)
list(TRANSFORM REY_LUA_SOURCES PREPEND src/thirdParty/lua/)
list(TRANSFORM REY_LUA_SOURCES APPEND .c)
set_source_files_properties(${REY_LUA_SOURCES} PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-w;-include;${CMAKE_CURRENT_SOURCE_DIR}/src/script/LuaSetup.h")
add_library(ReyEngineComponentScript STATIC src/script/Script.cpp ${REY_LUA_SOURCES})
target_include_directories(ReyEngineComponentScript PUBLIC src/script src/thirdParty/lua)
target_link_libraries(ReyEngineComponentScript PUBLIC ReyEngineDMath)
target_compile_features(ReyEngineComponentScript PUBLIC cxx_std_23)
target_compile_options(ReyEngineComponentScript PRIVATE -ffp-contract=off)

# rey_dmath_guard(<target> <file>...): before <target> builds, whenever one of the files has changed, fail if any calls
# the C library's maths (std::sin and the rest) instead of DMath (see cmake/DMathGuard.cmake). For a simulation's
# sources, which must play out the same everywhere. Paths are from the calling CMakeLists.txt's directory.
set(REY_DMATH_GUARD_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DMathGuard.cmake" CACHE INTERNAL "")
function(rey_dmath_guard target)
    list(TRANSFORM ARGN PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" OUTPUT_VARIABLE paths)
    list(JOIN paths "|" files)
    set(stamp "${CMAKE_CURRENT_BINARY_DIR}/${target}_dmath_guard.stamp")
    add_custom_command(
        OUTPUT ${stamp}
        COMMAND ${CMAKE_COMMAND} "-DFILES=${files}" -DSTAMP=${stamp} -P ${REY_DMATH_GUARD_SCRIPT}
        DEPENDS ${paths} ${REY_DMATH_GUARD_SCRIPT}
        COMMENT "Checking ${target}'s simulation code uses DMath"
        VERBATIM
    )
    add_custom_target(${target}_dmath_guard DEPENDS ${stamp})
    add_dependencies(${target} ${target}_dmath_guard)
endfunction()

# 3D physics: collision geometry, a tree to find it fast, the world of colliders and its queries (rays, capsules), and
# a character controller. Maths only, nothing of raylib, so it builds and tests headless. Kept apart from any 2D physics.
add_library(ReyEngineComponentPhysics3D STATIC
    src/physics3d/Geometry3D.cpp
    src/physics3d/Bvh3D.cpp
    src/physics3d/PhysicsWorld3D.cpp
    src/physics3d/CharacterController3D.cpp
    src/physics3d/Debris3D.cpp
    src/physics3d/Convex3D.cpp
    src/physics3d/Destructible3D.cpp
    src/physics3d/ConvexHull3D.cpp
    src/physics3d/RigidBodies3D.cpp
    src/physics3d/Structure3D.cpp
    src/physics3d/NavGrid3D.cpp
    src/physics3d/Vehicle3D.cpp
    src/physics3d/Crumple3D.cpp
)
target_include_directories(ReyEngineComponentPhysics3D PUBLIC src/physics3d)
target_link_libraries(ReyEngineComponentPhysics3D PUBLIC ReyEngineMath3D ReyEngineDMath)
# a replay must play out the same: a*b+c is never fused into one differently rounded operation, and its maths is DMath's
target_compile_options(ReyEngineComponentPhysics3D PRIVATE -ffp-contract=off)
rey_dmath_guard(ReyEngineComponentPhysics3D
    src/physics3d/Geometry3D.cpp src/physics3d/Geometry3D.h
    src/physics3d/Bvh3D.cpp src/physics3d/Bvh3D.h
    src/physics3d/PhysicsWorld3D.cpp src/physics3d/PhysicsWorld3D.h
    src/physics3d/CharacterController3D.cpp src/physics3d/CharacterController3D.h
    src/physics3d/Debris3D.cpp src/physics3d/Debris3D.h
    src/physics3d/Convex3D.cpp src/physics3d/Convex3D.h
    src/physics3d/Destructible3D.cpp src/physics3d/Destructible3D.h
    src/physics3d/RigidMath3D.h
    src/physics3d/ConvexHull3D.cpp src/physics3d/ConvexHull3D.h
    src/physics3d/RigidBodies3D.cpp src/physics3d/RigidBodies3D.h
    src/physics3d/Structure3D.cpp src/physics3d/Structure3D.h
    src/physics3d/NavGrid3D.cpp src/physics3d/NavGrid3D.h
    src/physics3d/Vehicle3D.cpp src/physics3d/Vehicle3D.h
    src/physics3d/Crumple3D.cpp src/physics3d/Crumple3D.h
    src/math/ReyMath3D.h
)

# 3D skeletal animation: skeletons, clips, poses, blending, layers, and pose modifiers (IK, ragdolls, to come). Maths
# only, nothing of raylib, and deterministic: what hangs off bones (hit zones) is simulation. Drawing skinned meshes is
# ReyEngine3D's.
add_library(ReyEngineComponentAnimation3D STATIC
    src/animation3d/Skeleton.cpp
    src/animation3d/Pose.cpp
    src/animation3d/AnimationClip.cpp
    src/animation3d/Animator.cpp
)
target_include_directories(ReyEngineComponentAnimation3D PUBLIC src/animation3d)
target_link_libraries(ReyEngineComponentAnimation3D PUBLIC ReyEngineMath3D ReyEngineDMath)
target_compile_options(ReyEngineComponentAnimation3D PRIVATE -ffp-contract=off)
rey_dmath_guard(ReyEngineComponentAnimation3D
    src/animation3d/AnimMath3D.h
    src/animation3d/Skeleton.cpp src/animation3d/Skeleton.h
    src/animation3d/Pose.cpp src/animation3d/Pose.h
    src/animation3d/AnimationClip.cpp src/animation3d/AnimationClip.h
    src/animation3d/Animator.cpp src/animation3d/Animator.h
)

# cgltf, the engine's own build of raylib's copy: every cgltf_ name made rey_cgltf_, so it links beside raylib (which
# has its own) and needs nothing of it
set(REY_CGLTF_ORIGINAL ${CMAKE_CURRENT_SOURCE_DIR}/src/thirdParty/raylib/src/external/cgltf.h)
set(REY_CGLTF_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated/cgltf)
file(READ ${REY_CGLTF_ORIGINAL} REY_CGLTF_TEXT)
string(REPLACE "cgltf_" "rey_cgltf_" REY_CGLTF_TEXT "${REY_CGLTF_TEXT}")
file(CONFIGURE OUTPUT ${REY_CGLTF_GENERATED}/rey_cgltf.h CONTENT "${REY_CGLTF_TEXT}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${REY_CGLTF_ORIGINAL})
add_library(ReyEngineCgltf STATIC src/thirdParty/cgltf/rey_cgltf.c src/thirdParty/cgltf/rey_cgltf_float.cpp)
target_include_directories(ReyEngineCgltf PUBLIC ${REY_CGLTF_GENERATED})
set_target_properties(ReyEngineCgltf PROPERTIES C_STANDARD 99)

# skinned models from glTF: skeletons, clips and meshes as plain data, without raylib
add_library(ReyEngineComponentAnimation3DGltf STATIC src/animation3d/GltfImport.cpp)
target_include_directories(ReyEngineComponentAnimation3DGltf PUBLIC src/animation3d)
target_link_libraries(ReyEngineComponentAnimation3DGltf PUBLIC ReyEngineComponentAnimation3D PRIVATE ReyEngineCgltf)
target_compile_options(ReyEngineComponentAnimation3DGltf PRIVATE -ffp-contract=off)
rey_dmath_guard(ReyEngineComponentAnimation3DGltf src/animation3d/GltfImport.cpp src/animation3d/GltfImport.h)

#add_library(ReyEngineComponentNetwork STATIC
#    src/components/network/Network.cpp
#    src/components/network/UDP.cpp
#    src/components/network/TCP.cpp
#    src/components/Platform.cpp
#    src/components/CircBuf.cpp
#    src/components/SystemTime.cpp
#)

#target_link_libraries(ReyEngineComponentNetwork PUBLIC ComponentLogger)
#target_include_directories(ReyEngineComponentNetwork PUBLIC
#    src/components/network
#    src/components
#)

#link platform specific libraries
#if(WIN32)
#    target_link_libraries(ReyEngineComponentNetwork PUBLIC ws2_32)
#ELSE()
##    target_link_libraries(core PUBLIC dl)
#ENDIF()

##### ReyEngine2D
add_library(ReyEngine2D STATIC
        src/engine/Canvas.cpp
        src/engine/Widget.cpp
        src/engine/TextRenderView.cpp
        src/engine/TextEditHandler.cpp
        src/engine/Positionable2D.cpp
        src/engine/Window.cpp
        src/engine/GpuTimer.cpp
        src/engine/TestServer.cpp
        src/engine/Replay.cpp
        src/engine/TestServerSocket.c
        src/engine/WindowPrototype.cpp
        src/engine/Event.cpp
        src/engine/InputManager.cpp
        src/engine/InputActions.cpp
        src/engine/Application.cpp
        src/engine/ReyEngine.cpp
        src/engine/TypeTree.cpp
        src/audio/Sound.cpp

        src/components/SystemTime.cpp
        src/components/Platform.cpp
        src/components/Shader.cpp

        src/2d/Control.cpp
        src/2d/Layout.cpp
        src/2d/Button.cpp
        src/2d/LineEdit.cpp
        src/2d/RichTextEditor.cpp
        src/2d/TabContainer.cpp
        src/2d/Splitter.cpp
        src/2d/ScrollArea.cpp
        src/2d/TextureRect.cpp
        src/2d/Sprite.cpp
        src/2d/TileMap.cpp
        src/2d/Tree.cpp
        src/2d/Panel.cpp
        src/2d/FileBrowser.cpp
        src/2d/MenuBar.cpp
        src/2d/Table.cpp

        src/widgets/ColorPicker.cpp

        src/meta/CSVParser.cpp
        src/meta/XML.cpp
)

target_include_directories(ReyEngine2D PUBLIC
        src
        src/audio
        src/engine
        src/meta
        src/2d
        src/widgets
        src/lib
        src/thirdParty/xml
        src/thirdParty/uuid
        src/pathfinding
        src/physics
        src/components/
        src/components/easings
        src/thirdParty/font
)

target_link_libraries(ReyEngine2D ReyEngineMath3D) #plain signature, as the others for ReyEngine2D: transitive

##### ReyEngine3D
add_library(ReyEngine3D STATIC
        src/3d/ReyEngine3D.cpp
        src/3d/Canvas3D.cpp
        src/3d/Resources3D.cpp
        src/3d/Node3D.cpp
        src/3d/MeshInstance3D.cpp
        src/3d/LineMesh3D.cpp
        src/3d/Particles3D.cpp
        src/3d/Lines3D.cpp
        src/3d/SkinnedModel3D.cpp
        src/3d/Sky3D.cpp
)
# (the sky's painted once, pixel by pixel: always optimised, or it takes seconds in a debug build)
set_source_files_properties(src/3d/Sky3D.cpp PROPERTIES COMPILE_OPTIONS "-O2")

# most stuff is linked against and included with ReyEngine2D already. Since ReyEngine3D is linked against ReyEngine2D,
# there's no need to link against much new stuff (for now)
target_include_directories(ReyEngine3D PUBLIC
        src/3d
)

target_link_libraries(ReyEngine3D PUBLIC ReyEngine2D ReyEngineComponentAnimation3DGltf)

target_compile_features(ReyEngine2D PUBLIC cxx_std_23)
target_compile_options(ReyEngine2D PUBLIC -pthread)

#conditional compilations
if(REY_ENABLE_LUA)
    message(STATUS "REY_ENABLE_LUA is ON. Linking LUA!")
    add_subdirectory(src/thirdParty/lua)
    target_link_libraries(ReyEngine2D lua)
endif()
if(REY_ENABLE_YAML)
    message(STATUS "REY_ENABLE_YAML is ON. Linking YAML!")
    target_link_libraries(ReyEngine2D yaml-cpp::yaml-cpp)
endif()
if(REY_ENABLE_TIMESPEC_OPERATORS)
    message(STATUS "REY_ENABLE_TIMESPEC_OPERATORS is ON. Including CTimeOperators.h")
    target_compile_definitions(ReyEngine2D PUBLIC REY_ADD_TIMESPEC_OPERATORS)
endif()
#default compilations
target_link_libraries(ReyEngine2D raylib Threads::Threads ReyEngineComponentStringTools ReyEngineComponentFilesystem ReyEngineComponentLogger)

if (UNIX)
    target_link_libraries(ReyEngine2D stdc++fs dl)
endif (UNIX)
if (WIN32)
    target_link_libraries(ReyEngine2D ws2_32) #TestServer's sockets
endif (WIN32)
# native themes: only the platform being built for compiles its own (see src/meta/NativeTheme.h)
if (REY_ENABLE_NATIVE_THEME AND WIN32)
    target_sources(ReyEngine2D PRIVATE src/meta/NativeTheme.cpp src/meta/NativeThemeWin32Paint.cpp)
    target_link_libraries(ReyEngine2D uxtheme gdi32)
    target_compile_definitions(ReyEngine2D PUBLIC REY_NATIVE_THEME_WIN32)
endif()

##### TILE EDITOR
#add_executable(TileEditor
#    apps/TileEditor/src/main.cpp
#    apps/TileEditor/src/ui/UI.cpp
#    apps/TileEditor/src/TileEditor.cpp
#    apps/TileEditor/src/ui/TilePalette.cpp
#)
#
#target_include_directories(TileEditor PUBLIC apps/TileEditor/src)
#target_link_libraries(TileEditor ReyEngine2D)

#add_library(Editor STATIC
#    src/editor/Editor.cpp
#    src/editor/WidgetTree.cpp
#    src/editor/SceneTree.cpp
#    src/editor/Workspace.cpp
#    src/editor/Inspector.cpp
#    src/editor/InspectorWidgetFactory.cpp
#)

#target_include_directories(Editor PUBLIC
#    src/editor
#)

#target_link_libraries(Editor PUBLIC ReyEngine2D ReyEngine3D)

# Test Project
#add_executable( ReyEngineTest test/reyTestMain.cpp)
#target_link_libraries(ReyEngineTest Editor)

# Test Project
#add_executable( AbstractTreeTest test/treeTest.cpp src/meta/Logger.cpp)
#target_include_directories(AbstractTreeTest PUBLIC src/lib src/meta)
#target_link_libraries(AbstractTreeTest raylib)

# Test Project
if(REY_ENABLE_TESTS)
    message(STATUS "REY_ENABLE_TESTS is ON. Building ReyEngine tests")

    add_executable( NewEngineMain test/newEngineTestMain.cpp)
    target_link_libraries(NewEngineMain ReyEngine2D)

    add_executable( NewEngineBasic test/NewEngineTestBasic.cpp)
    target_link_libraries(NewEngineBasic ReyEngine2D)

    add_executable( NewEngineFonts test/NewEngineFonts.cpp)
    target_link_libraries(NewEngineFonts ReyEngine2D ReyEngineComponentArgParse)

    add_executable(ReyEngineThemeTest test/themeTest.cpp)
    target_link_libraries(ReyEngineThemeTest ReyEngine2D)

    add_executable(ReyEngineAStarTest test/reyengineAStarTest.cpp)
    target_link_libraries(ReyEngineAStarTest PUBLIC ReyEngine2D)

    add_executable(ArgParseTest test/argParseTest.cpp)
    target_link_libraries(ArgParseTest PUBLIC ReyEngineComponentArgParse)

    add_executable(FontCopyTest test/fontCopyTest.cpp)
    target_link_libraries(FontCopyTest PUBLIC ReyEngine2D)

    add_executable(ReyStarTest test/reyStarTest.cpp)
    target_link_libraries(ReyStarTest PUBLIC ReyEngine2D)

    add_executable(3dTest test/3dtest.cpp)
    target_link_libraries(3dTest PUBLIC ReyEngine3D)
endif()

# Headless unit tests: no window, each a program whose exit code is how many checks failed. Run with ctest.
if(REY_ENABLE_UNIT_TESTS)
    add_executable(ReyFocusGroupTest test/focusGroupTest.cpp)
    target_link_libraries(ReyFocusGroupTest PRIVATE ReyEngine2D)
    add_test(NAME ReyFocusGroupTest COMMAND ReyFocusGroupTest)
    message(STATUS "REY_ENABLE_UNIT_TESTS is ON. Building ReyEngine unit tests")
    enable_testing()
    # the maths types alone: proves ReyMath3D.h needs nothing of raylib
    add_executable(ReyMath3DTest test/unit/math3dTest.cpp)
    target_link_libraries(ReyMath3DTest PRIVATE ReyEngineMath3D)
    add_test(NAME ReyMath3DTest COMMAND ReyMath3DTest)
    # how loud and from which side a sound is heard: maths only, no raylib
    add_executable(ReyHearing3DTest test/unit/hearing3dTest.cpp)
    target_link_libraries(ReyHearing3DTest PRIVATE ReyEngineMath3D)
    target_include_directories(ReyHearing3DTest PRIVATE src/audio)
    add_test(NAME ReyHearing3DTest COMMAND ReyHearing3DTest)
    # sounds load without an audio device, and don't play
    add_executable(ReySoundTest test/unit/soundTest.cpp)
    target_link_libraries(ReySoundTest PRIVATE ReyEngine2D)
    add_test(NAME ReySoundTest COMMAND ReySoundTest)
    # and against raylib: the conversions, and that they agree with raylib's own maths
    # the shapes drawn without a mesh, and the order see-through things are drawn in: no window needed
    add_executable(ReyShapes3DTest test/unit/shapes3dTest.cpp)
    target_link_libraries(ReyShapes3DTest PRIVATE ReyEngineMath3D)
    target_include_directories(ReyShapes3DTest PRIVATE src/3d)
    add_test(NAME ReyShapes3DTest COMMAND ReyShapes3DTest)
    add_executable(ReyMath3DRaylibTest test/unit/math3dRaylibTest.cpp)
    target_link_libraries(ReyMath3DRaylibTest PRIVATE ReyEngine2D)
    add_test(NAME ReyMath3DRaylibTest COMMAND ReyMath3DRaylibTest)
    # deterministic maths: the same answers, to the bit, as when it was written (so as on every other platform)
    add_executable(ReyDMathTest test/unit/dmathTest.cpp)
    target_link_libraries(ReyDMathTest PRIVATE ReyEngineDMath)
    target_compile_options(ReyDMathTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyDMathTest COMMAND ReyDMathTest)
    # scripts: tasks, mistakes, the same every run
    add_executable(ReyScriptTest test/unit/scriptTest.cpp)
    target_link_libraries(ReyScriptTest PRIVATE ReyEngineComponentScript)
    add_test(NAME ReyScriptTest COMMAND ReyScriptTest)
    # skeletal animation, without raylib
    add_executable(ReyAnimation3DTest test/unit/animation3dTest.cpp)
    target_link_libraries(ReyAnimation3DTest PRIVATE ReyEngineComponentAnimation3D)
    target_compile_options(ReyAnimation3DTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyAnimation3DTest COMMAND ReyAnimation3DTest)
    add_executable(ReyGltfImportTest test/unit/gltfImportTest.cpp)
    target_link_libraries(ReyGltfImportTest PRIVATE ReyEngineComponentAnimation3DGltf)
    add_test(NAME ReyGltfImportTest COMMAND ReyGltfImportTest ${CMAKE_CURRENT_SOURCE_DIR}/test/unit/data)
    # the fixed physics step, and the _physics_process hook
    add_executable(ReyFixedStepTest test/unit/fixedStepTest.cpp)
    target_link_libraries(ReyFixedStepTest PRIVATE ReyEngine2D)
    add_test(NAME ReyFixedStepTest COMMAND ReyFixedStepTest)
    # a run recorded and played back: in a hidden window (skipped with nowhere to open one)
    add_executable(ReyReplayTest test/unit/replayTest.cpp)
    target_link_libraries(ReyReplayTest PRIVATE ReyEngine2D)
    add_test(NAME ReyReplayTest COMMAND ReyReplayTest)
    set_tests_properties(ReyReplayTest PROPERTIES SKIP_RETURN_CODE 77)
    # the splitter's sharing out of its length
    add_executable(ReySplitterTest test/unit/splitterTest.cpp)
    target_link_libraries(ReySplitterTest PRIVATE ReyEngine2D)
    add_test(NAME ReySplitterTest COMMAND ReySplitterTest)
    # modality and focus, on a canvas in a hidden window (skipped with nowhere to open one)
    add_executable(ReyModalTest test/unit/modalTest.cpp)
    target_link_libraries(ReyModalTest PRIVATE ReyEngine2D)
    add_test(NAME ReyModalTest COMMAND ReyModalTest)
    set_tests_properties(ReyModalTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
    # events: who's called, as subscribers and publishers come and go
    add_executable(ReyEventTest test/unit/eventTest.cpp)
    target_link_libraries(ReyEventTest PRIVATE ReyEngine2D)
    add_test(NAME ReyEventTest COMMAND ReyEventTest)
    # small helpers: rectangles, vectors, circles, transforms, and splitting text
    add_executable(ReyHelpersTest test/unit/helpersTest.cpp)
    target_link_libraries(ReyHelpersTest PRIVATE ReyEngine2D)
    add_test(NAME ReyHelpersTest COMMAND ReyHelpersTest)
    # where widgets are on a canvas whose camera is panned, zoomed or turned, in a hidden window (skipped with nowhere to open one)
    add_executable(ReyCanvasCameraTest test/unit/canvasCameraTest.cpp)
    target_link_libraries(ReyCanvasCameraTest PRIVATE ReyEngine2D)
    add_test(NAME ReyCanvasCameraTest COMMAND ReyCanvasCameraTest)
    set_tests_properties(ReyCanvasCameraTest PROPERTIES SKIP_RETURN_CODE 77)
    # what's drawn on such a canvas, clipped or in a canvas of its own, and clicks on it, in a hidden window (skipped with nowhere to open one)
    add_executable(ReyCanvasDrawTest test/unit/canvasDrawTest.cpp)
    target_link_libraries(ReyCanvasDrawTest PRIVATE ReyEngine2D)
    add_test(NAME ReyCanvasDrawTest COMMAND ReyCanvasDrawTest)
    set_tests_properties(ReyCanvasDrawTest PROPERTIES SKIP_RETURN_CODE 77)
    # where nested widgets are, and a layout's ratios as children come and go, in a hidden window (skipped with nowhere to open one)
    add_executable(ReyLayoutTest test/unit/layoutTest.cpp)
    target_link_libraries(ReyLayoutTest PRIVATE ReyEngine2D)
    add_test(NAME ReyLayoutTest COMMAND ReyLayoutTest)
    set_tests_properties(ReyLayoutTest PROPERTIES SKIP_RETURN_CODE 77)
    # textures and shaders, in a hidden window (skipped with nowhere to open one)
    add_executable(ReyGpuResourceTest test/unit/gpuResourceTest.cpp)
    target_link_libraries(ReyGpuResourceTest PRIVATE ReyEngine2D)
    add_test(NAME ReyGpuResourceTest COMMAND ReyGpuResourceTest)
    set_tests_properties(ReyGpuResourceTest PROPERTIES SKIP_RETURN_CODE 77)
    # what a path's "~" means, and reading a file
    add_executable(ReyPathTest test/unit/pathTest.cpp)
    target_link_libraries(ReyPathTest PRIVATE ReyEngineComponentFilesystem ReyEngineComponentLogger)
    add_test(NAME ReyPathTest COMMAND ReyPathTest)
    # 3D physics, without raylib: geometry, the tree, the world's queries, and the character controller
    add_executable(ReyPhysics3DTest test/unit/physics3dTest.cpp)
    target_link_libraries(ReyPhysics3DTest PRIVATE ReyEngineComponentPhysics3D)
    add_test(NAME ReyPhysics3DTest COMMAND ReyPhysics3DTest)
    # the sky's picture: painted without a window
    add_executable(ReySky3DTest test/unit/sky3dTest.cpp)
    target_link_libraries(ReySky3DTest PRIVATE ReyEngine3D)
    add_test(NAME ReySky3DTest COMMAND ReySky3DTest)
    # flat things at one height drawn in order: their pixels, from a hidden window (skipped with nowhere to open one)
    add_executable(ReyDecal3DTest test/unit/decal3dTest.cpp)
    target_link_libraries(ReyDecal3DTest PRIVATE ReyEngine3D)
    add_test(NAME ReyDecal3DTest COMMAND ReyDecal3DTest)
    set_tests_properties(ReyDecal3DTest PROPERTIES SKIP_RETURN_CODE 77)
    # skinned models' textures: one texture of their images, nearest or smooth, drawn in one go as part by part
    add_executable(ReySkinnedTexture3DTest test/unit/skinnedTexture3dTest.cpp)
    target_link_libraries(ReySkinnedTexture3DTest PRIVATE ReyEngine3D)
    add_test(NAME ReySkinnedTexture3DTest COMMAND ReySkinnedTexture3DTest)
    set_tests_properties(ReySkinnedTexture3DTest PROPERTIES SKIP_RETURN_CODE 77)
    add_executable(ReyTypeTreeCastTest test/unit/typeTreeCastTest.cpp)
    target_link_libraries(ReyTypeTreeCastTest PRIVATE ReyEngine3D)
    add_test(NAME ReyTypeTreeCastTest COMMAND ReyTypeTreeCastTest)
    add_executable(ReyFrustum3DTest test/unit/frustum3dTest.cpp)
    target_link_libraries(ReyFrustum3DTest PRIVATE ReyEngine3D)
    add_test(NAME ReyFrustum3DTest COMMAND ReyFrustum3DTest ${CMAKE_CURRENT_SOURCE_DIR}/test/unit/data)
    add_executable(ReyDebris3DTest test/unit/debris3dTest.cpp)
    target_link_libraries(ReyDebris3DTest PRIVATE ReyEngineComponentPhysics3D)
    add_test(NAME ReyDebris3DTest COMMAND ReyDebris3DTest)
    add_executable(ReyNavGrid3DTest test/unit/navGrid3dTest.cpp)
    target_link_libraries(ReyNavGrid3DTest PRIVATE ReyEngineComponentPhysics3D)
    add_test(NAME ReyNavGrid3DTest COMMAND ReyNavGrid3DTest)
    add_executable(ReyDestructible3DTest test/unit/destructible3dTest.cpp)
    target_link_libraries(ReyDestructible3DTest PRIVATE ReyEngineComponentPhysics3D)
    target_compile_options(ReyDestructible3DTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyDestructible3DTest COMMAND ReyDestructible3DTest)
    add_executable(ReyDestructibleCollision3DTest test/unit/destructibleCollision3dTest.cpp)
    target_link_libraries(ReyDestructibleCollision3DTest PRIVATE ReyEngineComponentPhysics3D)
    add_test(NAME ReyDestructibleCollision3DTest COMMAND ReyDestructibleCollision3DTest)
    # rigid bodies: convex hulls' mass and contacts, and the solver (stacking, friction, bouncing, sleeping, determinism)
    add_executable(ReyRigidBodies3DTest test/unit/rigidBodies3dTest.cpp)
    target_link_libraries(ReyRigidBodies3DTest PRIVATE ReyEngineComponentPhysics3D)
    target_compile_options(ReyRigidBodies3DTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyRigidBodies3DTest COMMAND ReyRigidBodies3DTest)
    add_executable(ReyCharacterController3DTest test/unit/characterController3dTest.cpp)
    target_link_libraries(ReyCharacterController3DTest PRIVATE ReyEngineComponentPhysics3D)
    add_test(NAME ReyCharacterController3DTest COMMAND ReyCharacterController3DTest)
    # a wheeled vehicle: settling, driving, shifting, braking, turning, climbing, kerbs, righting, determinism
    add_executable(ReyVehicle3DTest test/unit/vehicle3dTest.cpp)
    target_link_libraries(ReyVehicle3DTest PRIVATE ReyEngineComponentPhysics3D)
    target_compile_options(ReyVehicle3DTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyVehicle3DTest COMMAND ReyVehicle3DTest)
    # a lattice that crumples: energy taken giving way, deeper the faster, only where weak, poles, rigid motion out, the grid
    add_executable(ReyCrumple3DTest test/unit/crumple3dTest.cpp)
    target_link_libraries(ReyCrumple3DTest PRIVATE ReyEngineComponentPhysics3D)
    target_compile_options(ReyCrumple3DTest PRIVATE -ffp-contract=off)
    add_test(NAME ReyCrumple3DTest COMMAND ReyCrumple3DTest)
endif()

##########################################
#configure install dir
if(DEFINED ENV{REYENGINE_RESOURCE_DIR})
    set(RESOURCE_INSTALL_DIR "$ENV{REYENGINE_RESOURCE_DIR}")
    message(STATUS "REYENGINE_RESOURCE_DIR is set. Installing resources to: ${RESOURCE_INSTALL_DIR}")
else()
    set(RESOURCE_INSTALL_DIR "bin/reyengine/resources")
    message(STATUS "REYENGINE_RESOURCE_DIR not set. Defaulting to: ${RESOURCE_INSTALL_DIR}")
endif()

copy_file(reyengine/resources/icons/document.png ${RESOURCE_INSTALL_DIR}/icons)
copy_file(reyengine/resources/icons/folder.png ${RESOURCE_INSTALL_DIR}/icons)
copy_file(reyengine/resources/fonts/FiraCode-Bold.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/FiraCode-Light.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/FiraCode-Medium.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/FiraCode-Regular.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/FiraCode-Retina.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/FiraCode-SemiBold.ttf ${RESOURCE_INSTALL_DIR}/fonts)
copy_file(reyengine/resources/fonts/RobotoFlex.ttf ${RESOURCE_INSTALL_DIR}/fonts)

# test resources
if(REY_ENABLE_TESTS)
    copy_file(test/characters.png ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/test.lua ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/xmltest.xml ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/spritesheet.png ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/csvTest.csv ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/3d/suzanne.obj ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/10x10_checkered_board.png ${RESOURCE_INSTALL_DIR}/test/)
    copy_file(test/tiles.png ${RESOURCE_INSTALL_DIR}/test/)
endif()
get_property(ALL_RESOURCE_FILES GLOBAL PROPERTY RESOURCE_FILES)
add_custom_target(CopyResources ALL DEPENDS ${ALL_RESOURCE_FILES})