# Shared by desktop/CMakeLists.txt and any host build of the Graphite Automotive UX5 view.
set(BRVD_GRAPHITE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(BRVD_GRAPHITE_MODEL_SOURCES "${BRVD_GRAPHITE_DIR}/model.cpp")
set(BRVD_GRAPHITE_VIEW_SOURCES
    "${BRVD_GRAPHITE_DIR}/view.cpp"
    "${BRVD_GRAPHITE_DIR}/status_bar.cpp"
    "${BRVD_GRAPHITE_DIR}/assets/brvd_icons.c"
    "${BRVD_GRAPHITE_DIR}/assets/honda_brv_photo.c"
    "${BRVD_GRAPHITE_DIR}/assets/status_icons.c"
    "${BRVD_GRAPHITE_DIR}/fonts/brvd_bold_14.c"
    "${BRVD_GRAPHITE_DIR}/fonts/brvd_bold_16.c"
    "${BRVD_GRAPHITE_DIR}/fonts/brvd_bold_22.c"
    "${BRVD_GRAPHITE_DIR}/fonts/brvd_bold_28.c"
    "${BRVD_GRAPHITE_DIR}/fonts/brvd_bold_88.c")
