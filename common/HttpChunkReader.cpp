#include "HttpChunkReader.h"

#include <algorithm>
#include <curl/curl.h>
#include <sstream>
#include <tuple>

namespace fview
{
namespace
{
// Appends what curl received to the std::vector<uint8_t> given as CURLOPT_WRITEDATA. The
// signature is curl_write_callback's exactly: curl calls it through that type.
size_t writeCallback(char* contents, size_t size, size_t nmemb, void* userData)
{
  const size_t totalSize{size * nmemb};
  auto* data{static_cast<std::vector<uint8_t>*>(userData)};

  data->insert(data->end(), contents, contents + totalSize);
  return totalSize;
}

// curl_easy_setopt() and curl_easy_getinfo() take their value through a C variadic, which
// checks nothing: a value of the wrong type compiles and is undefined behaviour (an int where
// curl reads a long is one on 64-bit Linux). These accept only the types curl documents for
// each kind of option, and are the one place the variadics are called.
CURLcode setOption(CURL* curl, CURLoption option, long value)
{
  return curl_easy_setopt(curl, option, value);  // NOLINT(*-vararg)
}

CURLcode setOption(CURL* curl, CURLoption option, const char* value)
{
  return curl_easy_setopt(curl, option, value);  // NOLINT(*-vararg)
}

CURLcode setOption(CURL* curl, CURLoption option, void* value)
{
  return curl_easy_setopt(curl, option, value);  // NOLINT(*-vararg)
}

CURLcode setOption(CURL* curl, CURLoption option, curl_write_callback value)
{
  return curl_easy_setopt(curl, option, value);  // NOLINT(*-vararg)
}

// Two names rather than overloads: curl_off_t is long on 64-bit Linux.
CURLcode getLongInfo(CURL* curl, CURLINFO info, long* value)
{
  return curl_easy_getinfo(curl, info, value);  // NOLINT(*-vararg)
}

CURLcode getOffsetInfo(CURL* curl, CURLINFO info, curl_off_t* value)
{
  return curl_easy_getinfo(curl, info, value);  // NOLINT(*-vararg)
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
    setOption(curl, CURLOPT_URL, _url.c_str());

    // Set range header for chunk reading
    const uint64_t endOffset{_currentOffset + bytesToRead - 1};
    std::ostringstream rangeHeader;
    rangeHeader << _currentOffset << "-" << endOffset;
    setOption(curl, CURLOPT_RANGE, rangeHeader.str().c_str());

    // Set callback for writing data
    setOption(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    setOption(curl, CURLOPT_WRITEDATA, &chunk->data);

    // Set timeouts
    setOption(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    setOption(curl, CURLOPT_TIMEOUT, 300L);

    // Follow redirects
    setOption(curl, CURLOPT_FOLLOWLOCATION, 1L);
    setOption(curl, CURLOPT_MAXREDIRS, 5L);

    // Set User-Agent
    setOption(curl, CURLOPT_USERAGENT, "FViewV5/1.0");

    // Accept partial content
    setOption(curl, CURLOPT_HTTP_VERSION, static_cast<long>(CURL_HTTP_VERSION_1_1));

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
    getLongInfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);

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
    chunk->descriptor.isLastChunk = (_fileSize <= _currentOffset);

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
    setOption(curl, CURLOPT_URL, url.c_str());

    // Use HEAD request to get file size without downloading content
    setOption(curl, CURLOPT_NOBODY, 1L);

    // Set timeouts
    setOption(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    setOption(curl, CURLOPT_TIMEOUT, 60L);

    // Follow redirects
    setOption(curl, CURLOPT_FOLLOWLOCATION, 1L);
    setOption(curl, CURLOPT_MAXREDIRS, 5L);

    // Set User-Agent
    setOption(curl, CURLOPT_USERAGENT, "FViewV5/1.0");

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
    getLongInfo(curl, CURLINFO_RESPONSE_CODE, &responseCode);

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
    res = getOffsetInfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &contentLength);

    if (res == CURLE_OK && 0 <= contentLength)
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