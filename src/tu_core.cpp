// tu_core.cpp - Core translation unit: logging, math, containers, serialization, file IO.
//
// Built when XX_UNITY_BUILD is OFF; the single-unit build still goes through xx.cpp.
// Every engine .cpp belongs to exactly one TU, so add new files to the TU matching their layer.
// Rationale, group boundaries and the verification gate: docs/tu-split-plan.md

#include "xx_log.cpp"
#include "xx_time.cpp"
#include "xx_string.cpp"
#include "xx_affine.cpp"
#include "xx_data.cpp"
#include "xx_file.cpp"
#include "xx_zstd.cpp"
#include "xx_lmdb.cpp"
#include "xx_grid2dbox.cpp"
#include "xx_curvemovepath.cpp"
#include "xx_math.cpp"
#include "xx_rectpacker.cpp"
#include "xx_rnd.cpp"
#include "xx_shaker.cpp"
#include "xx_space_.cpp"
