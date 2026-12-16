#include "ClipboardPath.hpp"

#ifndef __APPLE__
// Non-macOS stub: clipboard-file paste is macOS-only (NSPasteboard
// in ClipboardPath.mm). Returns empty path; callers fall back to
// the file browser. Compiles to nothing on macOS.
std::string getClipboardFilePath() {
	return std::string();
}
#endif
