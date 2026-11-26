#include "HttpChunkReader.h"

#include <algorithm>
#include <curl/curl.h>
#include <sstream>
#include <tuple>

namespace fview
{
namespace
{
// Callback function for writing data received from curl
size_t writeCallback(void* contents, size_t size, size_t nmemb, std::vector<uint8_t>* data)
{
  const size_t totalSize{size * nmemb};
  const auto* bytes{static_cast<const uint8_t*>(contents)};

  data->insert(data->end(), bytes, bytes + totalSize);
  return totalSize;
}
}  // namespace

FileInfo HttpChunkReader::open(const std::string& url, uint64_t position)
{
  // Close any existing connection
  close();

  _url = url;

  // Get file info via HTTP HEAD request
  FileInfo info{getFileInfo(url)};

  if (!info.exists)
  {
    _isOpen = false;
    return info;
  }

  _fileSize = info.fileSize;
  _currentOffset = position;
  _isOpen = true;

  return info;
}

FileInfo HttpChunkReader::info()
{
  FileInfo info{};
  info.fileSize = _fileSize;
  info.exists = _isOpen;
  info.errorMessage = _isOpen ? "" : "HTTP connection not open";
  return info;
}

void HttpChunkReader::close()
{
  _isOpen = false;
  _currentOffset = 0;
  _fileSize = 0;
  _url.clear();
}

std::pair<uint64_t, size_t> HttpChunkReader::computeBackwardRange(
  uint64_t fileSize, uint64_t position, size_t chunkSize)
{
  // Mirrors DiskChunkReader::read()'s backward-read math: clamp position to the file
  // size, clamp chunkSize so the range never starts before byte 0, then step back.
  position = fileSize <= position ? fileSize : position;
  // Parenthesized to defeat the min/max macros windows.h defines (pulled in via curl.h);
  // this translation unit has no NOMINMAX, matching its existing style (see read()
  // above, which avoids std::min/std::max for the same reason).
  chunkSize = (std::min)(chunkSize, static_cast<size_t>(position));
  return {position - chunkSize, chunkSize};
}

ChunkPtr HttpChunkReader::read(size_t chunkSize, uint64_t position, bool readBackward)
{
  if (readBackward)
  {
    std::tie(position, chunkSize) = computeBackwardRange(_fileSize, position, chunkSize);
  }
  _currentOffset = position;
  auto chunk{readAtCurrentOffset(chunkSize)};
  chunk->descriptor.readBackward = readBackward;
  if (chunk->descriptor.isError)
  {
    setErrorExtent(chunk->descriptor, position, chunkSize, _fileSize);
  }
  return chunk;
}

ChunkPtr HttpChunkReader::read(size_t chunkSize)
{
  auto chunk{readAtCurrentOffset(chunkSize)};
  if (chunk->descriptor.isError)
  {
    setErrorExtent(chunk->descriptor, chunk->descriptor.fileOffset, chunkSize, _fileSize);
  }
  return chunk;
}

ChunkPtr HttpChunkReader::readAtCurrentOffset(size_t chunkSize)
{
  auto chunk{std::make_shared<Chunk>()};

  chunk->descriptor.fileOffset = _currentOffset;
  chunk->descriptor.byteCount = 0;
  chunk->descriptor.isError = false;

  if (!_isOpen)
  {
    chunk->descriptor.isError = true;
    chunk->descriptor.errorMessage = "HTTP connection not open";
    chunk->descriptor.isLastChunk = true;
    return chunk;
  }

  CURL* curl{nullptr};
  CURLcode res{CURLE_OK};

  try
  {
    // Calculate actual bytes to read
    const uint64_t remainingBytes{_currentOffset < _fileSize ? _fileSize - _currentOffset : 0};
    const uint64_t bytesToReadU64{remainingBytes < static_cast<uint64_t>(chunkSize) ? remainingBytes : static_cast<uint64_t>(chunkSize)};
    const size_t bytesToRead{static_cast<size_t>(bytesToReadU64)};

    // Initialize curl
    curl = curl_easy_init();
    if (!curl)
    {
      chunk->descriptor.isError = true;
      chunk->descriptor.errorMessage = "Failed to initialize libcurl";
      chunk->descriptor.isLastChunk = true;
      return chunk;
    }

    // Set URL
    curl_easy_setopt(curl, CURLOPT_URL, _url.c_str());

    // Set range header for chunk reading
    const uint64_t endOffset{_currentOffset + bytesToRead - 1};
    std::ostringstream rangeHeader;
    rangeHeader << _currentOffset << "-" << endOffset;
    curl_easy_setopt(curl, CURLOPT_RANGE, rangeHeader.str().c_str());

    // Set callback for writing data
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &chunk->data);

    // Set timeouts
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);

    // Follow redirects
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);

    // Set User-Agent
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "FViewV5/1.0");

    // Accept partial content
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);

    // Perform the request
    res = curl_easy_perform(curl);

    if (res != CURLE_OK)
    {
      chunk->descriptor.isError = true;
      chunk->descriptor.errorMessage = "HTTP request failed: " + std::string(curl_easy_strerror(res));
      chunk->descriptor.isLastChunk = true;
      curl_easy_cleanup(curl);
      return chunk;
    }

    // Check HTTP response code
    long responseCode{0};
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);

    if (responseCode != 200 && responseCode != 206)
    {
      chunk->descriptor.isError = true;
      std::ostringstream errorMsg;
      errorMsg << "HTTP request failed with status code: " << responseCode;

      if (responseCode == 404)
      {
        errorMsg << " (Not Found)";
      }
      else if (responseCode == 416)
      {
        errorMsg << " (Range Not Satisfiable)";
      }

      chunk->descriptor.errorMessage = errorMsg.str();
      chunk->descriptor.isLastChunk = true;
      curl_easy_cleanup(curl);
      return chunk;
    }

    // Update chunk descriptor with actual data received
    chunk->descriptor.byteCount = chunk->data.size();

    // Update current offset
    _currentOffset += chunk->descriptor.byteCount;

    // Check if this is the last chunk
    chunk->descriptor.isLastChunk = (_currentOffset >= _fileSize);

    curl_easy_cleanup(curl);
  }
  catch (const std::exception& e)
  {
    if (curl)
    {
      curl_easy_cleanup(curl);
    }
    chunk->descriptor.isError = true;
    chunk->descriptor.errorMessage = "Exception during HTTP request: " + std::string(e.what());
    chunk->descriptor.isLastChunk = true;
  }

  return chunk;
}

FileInfo HttpChunkReader::getFileInfo(const std::string& url)
{
  FileInfo info;

  CURL* curl{nullptr};
  CURLcode res{CURLE_OK};

  try
  {
    // Initialize curl
    curl = curl_easy_init();
    if (!curl)
    {
      info.exists = false;
      info.errorMessage = "Failed to initialize libcurl";
      return info;
    }

    // Set URL
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());

    // Use HEAD request to get file size without downloading content
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);

    // Set timeouts
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    // Follow redirects
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);

    // Set User-Agent
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "FViewV5/1.0");

    // Perform the HEAD request
    res = curl_easy_perform(curl);

    if (res != CURLE_OK)
    {
      info.exists = false;
      info.errorMessage = "HTTP HEAD request failed: " + std::string(curl_easy_strerror(res));
      curl_easy_cleanup(curl);
      return info;
    }

    // Check HTTP response code
    long responseCode{0};
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);

    if (responseCode != 200)
    {
      info.exists = false;
      std::ostringstream errorMsg;
      errorMsg << "HTTP HEAD request failed with status code: " << responseCode;

      if (responseCode == 404)
      {
        errorMsg << " (Not Found)";
      }
      else if (responseCode == 403)
      {
        errorMsg << " (Forbidden)";
      }

      info.errorMessage = errorMsg.str();
      curl_easy_cleanup(curl);
      return info;
    }

    // Get content length
    curl_off_t contentLength{-1};
    res = curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &contentLength);

    if (res == CURLE_OK && contentLength >= 0)
    {
      info.fileSize = static_cast<uint64_t>(contentLength);
      info.exists = true;
    }
    else
    {
      // Some servers don't provide Content-Length for HEAD requests
      // In this case, we'll mark the file as existing but with unknown size
      info.fileSize = 0;
      info.exists = true;
      info.errorMessage = "File exists but size unknown (server did not provide Content-Length)";
    }

    curl_easy_cleanup(curl);
  }
  catch (const std::exception& e)
  {
    if (curl)
    {
      curl_easy_cleanup(curl);
    }
    info.exists = false;
    info.errorMessage = "Exception during HTTP HEAD request: " + std::string(e.what());
  }

  return info;
}
}