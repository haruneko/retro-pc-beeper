if(NOT EXISTS "${VST3_SDK_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "VST3_SDK_DIR に SDK の場所を渡す(tools/fetch-sdk.sh で取得)")
endif()

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT ON CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)
add_subdirectory("${VST3_SDK_DIR}" vst3sdk)
smtg_enable_vst3_sdk()

smtg_add_vst3plugin(Retro-PC-Beeper
  ids.h plugin.h plugin.cpp factory.cpp
  "${VST3_SDK_DIR}/public.sdk/source/vst/vstsinglecomponenteffect.cpp")
target_link_libraries(Retro-PC-Beeper PRIVATE rpb_core sdk)
target_compile_definitions(Retro-PC-Beeper PRIVATE RPB_VERSION="${PROJECT_VERSION}")
if(MSVC)
  target_compile_options(Retro-PC-Beeper PRIVATE /utf-8)
endif()
