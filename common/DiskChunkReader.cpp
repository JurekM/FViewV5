#include <filesystem>
#include <fstream>

#include "DiskChunkReader.h"
#include "FileInfo.h"

namespace fview
{
FileInfo DiskChunkReader::open(const std::string& filePath, uint64_t position)
{
  // Close any existing file
  close();

  // Get file info first
  FileInfo info{getFileInfo(filePath)};

  if (!info.exists)
  {
    return info;
  }

  // Open file for reading
  _file.open(filePath, std::ios::binary);

  if (!_file.is_open())
  {
    info.exists = false;
    info.errorMessage = "Failed to open file";  // the caller knows which: it names the path
    return info;
  }

  _filePath = filePath;
  _fileSize = info.fileSize;

  position = _fileSize <= position ? _fileSize : position;
  _file.seekg(static_cast<std::streamoff>(position));

  return info;
}

FileInfo DiskChunkReader::info()
{
  FileInfo info{};
  info.fileSize = _fileSize;
  info.exists = _file.is_open();
  info.errorMessage = info.exists ? "" : "File not open";
  return info;
}

void DiskChunkReader::close()
{
  if (_file.is_open())
  {
    _file.close();
  }

  _fileSize = 0;
  _filePath.clear();
}

ChunkPtr DiskChunkReader::read(size_t chunkSize, uint64_t position, bool readBackward)
{
  // An I/O error closes the stream (see read() below), and tellg() on a closed stream is
  // -1 -- which became a file size of 2^64-1. Keep the last size known; the read below
  // then reports "File not open".
  if (_file.is_open())
  {
    _file.seekg(0, std::ios::end);
    _fileSize = _file.tellg();
  }

  if (readBackward)
  {
    position = _fileSize <= position ? _fileSize : position;
    chunkSize = std::min(chunkSize, position);
    position = position - chunkSize;
  }
  else
  {
    chunkSize = std::min(chunkSize, _fileSize);
    position = _fileSize <= position ? _fileSize - chunkSize : position;
  }

  if (_file.is_open())
  {
    _file.seekg(static_cast<std::streamoff>(position), std::ios::beg);
  }

  auto chunk{read(chunkSize)};
  chunk->descriptor.readBackward = readBackward;
  if (chunk->descriptor.isError)
  {
    // The range this read asked for, which read() cannot know when the stream is closed.
    setErrorExtent(chunk->descriptor, position, chunkSize, _fileSize);
  }
  return chunk;
}

ChunkPtr DiskChunkReader::read(size_t chunkSize)
{
  auto chunk{std::make_shared<Chunk>()};
  auto& descriptor{chunk->descriptor};

  if (!_file.is_open())
  {
    descriptor.isError = true;
    descriptor.errorMessage = "ERROR: File not open";
    descriptor.isLastChunk = true;
    setErrorExtent(descriptor, descriptor.fileOffset, chunkSize, _fileSize);
    return chunk;
  }

  try
  {
    // Set initial descriptor values
    descriptor.fileOffset = _file.tellg();

    if (descriptor.fileOffset < _fileSize)
    {
      // Allocate buffer and read data, looping to handle short reads.
      // On Linux/WSL2 with 9P-backed filesystems, a single read() system call
      // may return fewer bytes than requested without signaling EOF.
      chunk->data.resize(chunkSize);
      size_t totalRead{0};
      while (totalRead < chunkSize && _file.good())
      {
        // read() takes char*; reading bytes through char* is what the language allows.
        // NOLINTNEXTLINE(*-reinterpret-cast)
        _file.read(reinterpret_cast<char*>(chunk->data.data()) + totalRead,
                   static_cast<std::streamsize>(chunkSize - totalRead));
        const size_t bytes{static_cast<size_t>(_file.gcount())};
        if (bytes == 0)
        {
          break;
        }
        totalRead += bytes;
      }
      // Chunk byte count is what we actually read from the file
      descriptor.byteCount = totalRead;
    }

    if (descriptor.byteCount < chunkSize)
    {
      // We resize the buffer for consistency, there is no requirement to do that.
      chunk->data.resize(static_cast<size_t>(descriptor.byteCount));
    }

    // Check if this is the last chunk
    descriptor.isLastChunk = _fileSize <= descriptor.fileOffset + descriptor.byteCount;

    if (_file.fail() && !_file.eof())
    {
      descriptor.isError = true;
      descriptor.errorMessage = "Failed to read data from file";
    }
  }
  catch (const std::exception& e)
  {
    descriptor.isError = true;
    descriptor.errorMessage = "Exception while reading file: " + std::string(e.what());
    descriptor.isLastChunk = true;
  }

  if (_file.bad())
  {
    // If bad is set, we have an I/O error.
    descriptor.isError = true;
    descriptor.errorMessage = "I/O error occurred while reading file";
    _file.close();
  }
  else if (!_file.good())
  {
    // If we tried reading beyond EOF, 'eof' and 'fail' may be set, but not 'bad'.
    _file.clear();
    _file.seekg(0, std::ios::end);
  }

  if (descriptor.isError)
  {
    setErrorExtent(descriptor, descriptor.fileOffset, chunkSize, _fileSize);
  }
  return chunk;
}

FileInfo DiskChunkReader::getFileInfo(const std::string& filePath)
{
  FileInfo info{};

  try
  {
    if (!std::filesystem::exists(filePath))
    {
      info.exists = false;
      info.errorMessage = "File does not exist";  // the caller knows which: it names the path
    }
    else
    {
      info.fileSize = static_cast<uint64_t>(std::filesystem::file_size(filePath));
      info.exists = true;
    }
  }
  catch (const std::exception& e)
  {
    info.exists = false;
    info.errorMessage = "Error accessing file: " + std::string(e.what());
  }

  return info;
}
}