// The log and the counted "not implemented" report of libd3d9metal (plain C++, usable from the Objective-C++ files too).
#pragma once

namespace d3d9gles {

// To stderr and to ~/Library/Logs/pirates64/d3d9gles.log (PIRATES_D3D9GLES_LOG overrides the path).
void Log(const char* format, ...) __attribute__((format(printf, 1, 2)));

// A method or a path that is not written yet: the first call logs its name, every call is counted, and
// DumpUnimplemented lists them with their counts, most called first (the device does when it is released).
void Unimplemented(const char* what);
void DumpUnimplemented();

// Feature census for the renderer work: with PIRATES_D3D9GLES_FEATURES set, Used counts the draws that use a
// fixed-function feature (listed with DumpUnimplemented). Cheap when the variable is unset.
bool FeatureCensus();
void Used(const char* format, ...) __attribute__((format(printf, 1, 2)));

// PIRATES_D3D9GLES_TRACE: Trace() is true when it is set (events below); TraceDraws() only for PIRATES_D3D9GLES_TRACE=draws,
// which also logs one line per draw (a firehose: hundreds of thousands of lines per scene).
bool Trace();
bool TraceDraws();
// An event worth knowing once: counted by its text, the first occurrence is logged, DumpUnimplemented lists the counts
// ("trace events, with counts"). Does nothing unless Trace().
void TraceEvent(const char* format, ...) __attribute__((format(printf, 1, 2)));

}  // namespace d3d9gles
