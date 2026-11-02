include_guard(GLOBAL)
# Porting macOS/Linux (rule 2 of CLAUDE.md): tests whose command line names the
# retail data or the evidence tree. When that tree is absent they are marked
# DISABLED, so ctest reports them as "Not Run (Disabled)" instead of failing; with
# the tree present (configure time) nothing changes. List from the add_test()
# calls that pass ${CMAKE_SOURCE_DIR}/data/retail or .../evidence; the generated
# names source_outer_session_*, source_outer_typed_* and window_input_session_B*
# (Windows runtime only) are not covered. retail_spline_contracts is not listed: it
# receives the meshdata path but reads no data, and passes without it. Include last from the root CMakeLists.txt.
set(SGN_RETAIL_DATA_TESTS
  all_retail_assets
  all_track_collision_data
  live_draw_batch_contracts
  model_anchor_adapter_contracts
  model_resource_ownership
  pcm_wave_catalog
  pmd_rig_assets
  retail_level_selection_contracts
  retail_vehicle_anchors_contracts
  retail_vehicle_load_contracts
  retail_vehicle_storage_ownership
  scene_resource_ownership
  session_effect_integration
  session_effect_resources_receiving
  source_cold_clock_input_platform_receiving
  source_cold_language_platform_retail
  source_force_feedback_scripted
  source_input_cold_session_receiving
  source_input_dispatch_session
  source_input_session_ownership
  track7_parallel_edge_witness
  vehicle_ai_automatic_contracts
  vehicle_contracts)
set(SGN_EVIDENCE_TESTS
  source_cold_platform_bootstrap
  source_cold_seed_time_platform_contract
  source_cold_seed_time_platform_native)
foreach(kind IN ITEMS RETAIL_DATA EVIDENCE)
  if(kind STREQUAL "RETAIL_DATA")
    set(required "${CMAKE_SOURCE_DIR}/data/retail")
  else()
    set(required "${CMAKE_SOURCE_DIR}/evidence")
  endif()
  if(NOT EXISTS "${required}")
    foreach(sgn_test IN LISTS SGN_${kind}_TESTS)
      if(TEST ${sgn_test})
        set_tests_properties(${sgn_test} PROPERTIES DISABLED TRUE)
      endif()
    endforeach()
  endif()
endforeach()
