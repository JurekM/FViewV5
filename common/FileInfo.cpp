#include "FileInfo.h"

// FileInfo is now a data-only structure
// File information retrieval methods have been moved to:
// - DiskChunkReader::getFileInfo() for local files
// - HttpChunkReader::getFileInfo() for HTTP URLs

namespace fview
{
// This file is intentionally minimal as FileInfo is now data-only
}