// DataProviderT.cpp
// Implementation of the on-demand file data provider core. The worker loop was
// moved verbatim from guiwin32/DataProvider.cpp:
// UTF-16 conversion became the injected _convert hook and the WM_USER_* posts
// became WorkerNotifier events; the session/invalidation logic is unchanged.

#include "DataProviderT.h"
#include "Utilities.h"
#include <spdlog/spdlog.h>

namespace fview
{

// Constructor - starts worker thread
template <typename CharT>
DataProviderT<CharT>::DataProviderT(BlockConverter convert)
  : _convert{std::move(convert)}
{
  _running = true;
  _workerThread = std::thread(&DataProviderT::workerThread, this);
}

// Destructor - stops worker thread
template <typename CharT>
DataProviderT<CharT>::~DataProviderT()
{
  SPDLOG_DEBUG("DataProvider: shutting down");
  shutdown();
}

template <typename CharT>
void DataProviderT<CharT>::setNotifier(WorkerNotifier* notifier)
{
  _notifier = notifier;
}

template <typename CharT>
void DataProviderT<CharT>::notifyEvent(NotifyEvent event)
{
  if (_notifier != nullptr)
  {
    _notifier->notify(event);
  }
}

template <typename CharT>
std::string DataProviderT<CharT>::effectiveOptions() const
{
  FormatterOptions options{_manager.formatterOptions()};
  for (const auto& [key, value] : _formatterOptions)
  {
    if (key.starts_with('*'))
    {
      options[key] = value;
    }
  }
  std::string text{asString(options)};
  while (!text.empty() && text.back() == ' ')
  {
    text.pop_back();
  }
  return text;
}

template <typename CharT>
void DataProviderT<CharT>::setFormatter(const std::string& name, const FormatterOptions& options)
{
  SPDLOG_DEBUG("setFormatter: name='{}' options({}): {}", name, options.size(), asString(options));

  // We do not wake up the worker thread here. There will be a later requestData() call
  // that will cause the worker to apply the new formatter.
  const std::lock_guard lock(_dataMutex);
  // A named update is a new formatter and brings its whole option set. An unnamed one
  // changes only the keys it names — an autowrap update after a resize sends just
  // *autowrap and *autowidth — so it merges into whatever is pending, and must not clear
  // a pending formatter switch either.
  if (!name.empty())
  {
    _newFormatterName = name;
    _newFormatterOptions = options;
  }
  else
  {
    for (const auto& [key, value] : options)
    {
      _newFormatterOptions[key] = value;
    }
  }
  _mustEraseResults = true;

  // Drop every coalescing anchor requestData() consults. Those checks compare
  // DataRequests, which say where to read and not how to format, so after a
  // formatter change an identical request is no longer "already covered" — it
  // now means different content and must reach the worker. Without this, the
  // requestData() that applies the new formatter is silently dropped and
  // nothing re-issues it, because this function deliberately does not wake the
  // worker: against an undelivered result always, and against the in-flight
  // request whenever the caller switches formatter in the window between
  // DataReady being posted and _activeRequest being reset.
  _activeRequest.reset();
  _resultQueue.clear();
}

// Shutdown worker thread
template <typename CharT>
void DataProviderT<CharT>::shutdown()
{
  if (_running)
  {
    _running = false;
    wakeup();

    if (_workerThread.joinable())
    {
      SPDLOG_DEBUG("join");
      _workerThread.join();
      SPDLOG_DEBUG("joined");
    }
  }
}

// Open file with initial data request
template <typename CharT>
void DataProviderT<CharT>::openFile(const std::string& filePath, const DataRequest& request)
{
  SPDLOG_DEBUG("open({})", filePath);

  const std::lock_guard lock(_dataMutex);

  // Clear all pending requests (new file invalidates everything)
  _newFilePath = filePath;
  _newFileSet = true;
  _requestQueue.clear();
  _requestQueue.push_back(std::make_shared<DataRequest>(request));
  _mustEraseResults = true;

  wakeup();
}

// Request data at specific location
template <typename CharT>
void DataProviderT<CharT>::requestData(const DataRequest& request)
{
  const std::lock_guard lock(_dataMutex);

  // Coalesce: a request identical to one already waiting brings no new
  // information — the queued copy reads the file when it runs. Dropping the
  // duplicate caps a starved-walk feedback loop (the GUI re-issues its unmet
  // request on every DataReady) at one queued copy; without this a slow
  // worker's queue floods with identical requests and every user action
  // waits behind them.
  //
  // Covered, not merely identical: the open read 68 lines from offset 0, the
  // first paint asked for 34 from offset 0, and both read the whole first chunk.
  if (_activeRequest && _activeRequest->covers(request))
  {
    SPDLOG_DEBUG("request: offset={} covered by the in-flight request - coalesced", request.position);
    return;
  }

  for (const auto& queued : _requestQueue)
  {
    if (queued && queued->covers(request))
    {
      SPDLOG_DEBUG("request: offset={} covered by a queued request - coalesced", request.position);
      return;
    }
  }

  // A result the GUI has not pulled yet also covers this request: re-reading
  // would only produce blocks the cache discards as already-covered. Once
  // getData() delivers it, an identical request is honored again.
  for (const auto& result : _resultQueue)
  {
    if (result && result->request.covers(request))
    {
      SPDLOG_DEBUG("request: offset={} covered by an undelivered result - coalesced", request.position);
      return;
    }
  }

  // Logged here, once it is known to be a read: logged on entry, a request the checks above
  // drop showed in the normal log as a read that never happened — five "requests" after a
  // Settings OK for one arrival.
  // A jump makes every older read obsolete: what is waiting goes, and the read in flight
  // will have its result dropped (see _jumpGeneration). Nothing may coalesce against that
  // read any more, or a request folded into it would never be served.
  if (request.direction == ReadDirection::BackThenForward)
  {
    if (!_requestQueue.empty() || !_resultQueue.empty() || _activeRequest)
    {
      SPDLOG_DEBUG("request: offset={} is a jump - drops {} queued, {} undelivered{}",
                   request.position, _requestQueue.size(), _resultQueue.size(),
                   _activeRequest ? ", and the read in flight" : "");
    }
    ++_jumpGeneration;
    _requestQueue.clear();
    _resultQueue.clear();
    _activeRequest.reset();
  }

  SPDLOG_INFO("request: offset={} bytes={} lines={} direction={}", request.position, request.bytes, request.lines, static_cast<int>(request.direction));
  _requestQueue.push_back(std::make_shared<DataRequest>(request));

  wakeup();
}

// Get file metadata
template <typename CharT>
DataProviderT<CharT>::FileMetadata DataProviderT<CharT>::getFileMetadata() const
{
  const std::lock_guard lock(_dataMutex);
  SPDLOG_TRACE("metadata file={} size={} valid={}", _metadata.filePath, _metadata.fileSize, _metadata.isValid);
  return _metadata;
}

// Get completed data
template <typename CharT>
DataProviderT<CharT>::DataResult DataProviderT<CharT>::getData()
{
  const std::lock_guard lock(_dataMutex);

  SPDLOG_TRACE("completed size={}", _resultQueue.size());

  const bool haveData{!_resultQueue.empty()};
  DataResult result{haveData ? std::move(*_resultQueue.front()) : DataResult{}};

  if (haveData)
  {
    _resultQueue.pop_front();
  }

  return result;
}

// Get last error
template <typename CharT>
std::string DataProviderT<CharT>::getLastError() const
{
  const std::lock_guard lock(_dataMutex);
  return _lastError;
}

// Number of requests waiting in the queue
template <typename CharT>
size_t DataProviderT<CharT>::queuedRequestCount() const
{
  const std::lock_guard lock(_dataMutex);
  return _requestQueue.size();
}

template <typename CharT>
void DataProviderT<CharT>::wakeup()
{
  _wakeupRequested = true;
  _dataCV.notify_one();
}

// Worker thread function
template <typename CharT>
void DataProviderT<CharT>::workerThread()
{
  SPDLOG_DEBUG("enter");

  while (_running)
  {
    std::optional<WorkerPass> pass{takeWork()};
    if (!pass)
    {
      break;
    }

    // A new file restarts the Manager with the pass's request, which covers the formatter,
    // the options and the read.
    if (_running && pass->newFile)
    {
      openFile(pass->request);
      pass->haveRequest = false;
      pass->haveFormatter = false;
      pass->haveOptions = false;
    }

    if (_running && (pass->haveFormatter || pass->haveOptions))
    {
      applyFormatter(pass->haveFormatter, pass->haveOptions);
    }

    if (_running && pass->haveRequest)
    {
      const DataRequest& request{pass->request};
      SPDLOG_DEBUG("manager->restart: offset={} bytes={} lines={} direction={}",
                  request.position, request.bytes, request.lines, static_cast<int>(request.direction));
      _manager.restart(request.position, request.bytes, request.lines, request.direction);
    }

    if (_running && _manager.hasMore())
    {
      readAndDeliver(pass->request, pass->generation);
    }

    {
      // Cleared only after DataReady is posted: a repaint racing the tail of
      // the read still coalesces instead of re-queueing the same request.
      const std::lock_guard lock(_dataMutex);
      _activeRequest.reset();
    }
  }

  SPDLOG_DEBUG("exit");
}

template <typename CharT>
std::optional<typename DataProviderT<CharT>::WorkerPass> DataProviderT<CharT>::takeWork()
{
  std::unique_lock lock(_dataMutex);

  // Wait until there is something to do or shutdown. A queued request counts on its own:
  // this loop takes one request per pass, and a burst queued while it was busy sets the
  // flag only once -- waiting on the flag alone left the rest queued, and each later
  // request woke the worker to serve the oldest one (seen with F2 held down).
  _dataCV.wait(lock, [this]
               {
                 return !_running || _wakeupRequested || !_requestQueue.empty();
               });

  SPDLOG_TRACE("wakeup running={} wakeupRequested={} eraseResults={} newFormatter={} newOptions={} requests={} newFile={}",
              _running.load(), _wakeupRequested, _mustEraseResults, _newFormatterName,
              _newFormatterOptions.size(), _requestQueue.size(), _newFilePath);

  if (!_running)
  {
    return std::nullopt;
  }

  _wakeupRequested = false;
  WorkerPass pass{};

  if (_mustEraseResults)
  {
    _mustEraseResults = false;
    _resultQueue.clear();
  }

  if (_newFileSet)
  {
    pass.newFile = true;
    _newFileSet = false;
    _filePath = std::move(_newFilePath);
    _newFilePath.clear();
    _lastError.clear();
    pass.request.lines = 200;
  }

  takeFormatterChanges(pass);

  // A queued request replaces the new file's default one, as it always has.
  if (!_requestQueue.empty() && _requestQueue.front())
  {
    pass.haveRequest = true;
    pass.request = std::move(*_requestQueue.front());
    _requestQueue.pop_front();
    _activeRequest = pass.request;
  }
  pass.generation = _jumpGeneration;
  return pass;
}

template <typename CharT>
void DataProviderT<CharT>::takeFormatterChanges(WorkerPass& pass)
{
  // On startup we will set formatter and options before a file is opened.
  // In that case we still have empty file path so cannot open it.
  if (!_newFormatterName.empty())
  {
    pass.haveFormatter = true;
    _formatterName = std::move(_newFormatterName);
    _newFormatterName.clear();
  }

  // The same rule here: a new formatter replaces the options, an options-only update
  // merges into them. Replacing on an options-only update is what lost every saved
  // option but the autowrap pair, and the next file opened built its formatter from
  // that: tab width 4 where the settings said 2.
  if (!_newFormatterOptions.empty())
  {
    pass.haveOptions = true;
    if (pass.haveFormatter)
    {
      _formatterOptions = std::move(_newFormatterOptions);
    }
    else
    {
      for (auto& [key, value] : _newFormatterOptions)
      {
        _formatterOptions[key] = std::move(value);
      }
    }
    _newFormatterOptions.clear();
  }
}

template <typename CharT>
void DataProviderT<CharT>::openFile(const DataRequest& request)
{
  // No more reading of the current file
  _manager.stop();
  // Remove all queued results
  while (_manager.hasMore())
  {
    _manager.getNext();
  }

  if (!_filePath.empty())
  {
    SPDLOG_DEBUG("manager::start: path={} reader={} format={} offset={} bytes={} lines={}",
                _filePath, "auto", _formatterName, request.position, request.bytes, request.lines);

    auto info{_manager.start(_filePath, "auto", _formatterName, _formatterOptions, request.position, request.bytes, request.lines)};
    // The display's reader and formatter: the ones that explain what the user sees.
    // Search, print and export build their own, logged at debug by Manager::start().
    SPDLOG_INFO("Display: {} reader, {} bytes, formatter {} with {}",
                _manager.inputType(), info.fileSize, _formatterName, effectiveOptions());
    _metadata.filePath = _filePath;
    _metadata.fileSize = info.fileSize;
    _metadata.isValid = info.exists;
    _metadata.message = info.errorMessage;
  }
  else
  {
    SPDLOG_DEBUG("manager::close: no file");
    _metadata = {};
  }

  notifyEvent(NotifyEvent::FileOpened);
}

template <typename CharT>
void DataProviderT<CharT>::applyFormatter(bool newFormatter, bool newOptions)
{
  SPDLOG_DEBUG("manager::setFormatter: formater={}:{} options={}:{}", newFormatter, _formatterName, newOptions, _formatterOptions.size());
  _manager.setFormatter(newFormatter ? _formatterName : "", _formatterOptions);
  // A new formatter is a user's switch; new options alone are mostly autowrap
  // following a resize, which happens every few seconds while the user drags.
  if (newFormatter)
  {
    SPDLOG_INFO("Display: formatter {} with {}", _formatterName, effectiveOptions());
  }
  else
  {
    SPDLOG_DEBUG("Display: formatter {} options now {}", _formatterName, effectiveOptions());
  }
}

template <typename CharT>
void DataProviderT<CharT>::readAndDeliver(const DataRequest& request, uint64_t generation)
{
  auto data{std::make_shared<DataResult>()};
  data->request = request;
  const unsigned addedLines{convertBlocks(*data)};

  bool superseded{false};
  if (!data->blocks.empty())
  {
    auto info{_manager.info()};
    {
      const std::lock_guard lock(_dataMutex);
      // A jump arrived while this was read: the view has left, and delivering it would
      // start the cache over at the old place.
      superseded = generation != _jumpGeneration;
      if (superseded)
      {
        SPDLOG_DEBUG("result for offset={} dropped: a jump arrived while it was read",
                     request.position);
      }
      else
      {
        _resultQueue.emplace_back(std::move(data));
      }
      _metadata.fileSize = info.fileSize;
    }
  }

  if (_running && addedLines != 0 && !superseded)
  {
    SPDLOG_DEBUG("DataReady lines={}", addedLines);
    notifyEvent(NotifyEvent::DataReady);
  }
}

template <typename CharT>
unsigned DataProviderT<CharT>::convertBlocks(DataResult& data)
{
  unsigned addedLines{0};
  for (auto& block : _manager.getNext())
  {
    addedLines += static_cast<unsigned>(block ? block->lines.size() : 0U);

    if (block)
    {
      SPDLOG_TRACE("got block with {} lines, total lines={}", block->lines.size(), addedLines);
    }

    // Convert to the GUI's block type (identity for UTF-8 consumers)
    if (block && !block->lines.empty())
    {
      data.blocks.emplace_back(_convert(block));
      const auto& back(data.blocks.back());
      [[maybe_unused]] const auto& first{*back->lines.begin()};  // read only by SPDLOG_TRACE
      [[maybe_unused]] const auto& last{*--back->lines.end()};
      SPDLOG_TRACE("block: lines={} "
                  "FIRST: range=({},{}) bytes={} buffer=({},{}) chars={} eof={} incomplete={} truncated={}"
                  " LAST: range=({},{}) bytes={} buffer=({},{}) chars={} eof={} incomplete={} truncated={}",
                  block->lines.size(),
                  first.fileOffset, first.nextOffset(), first.fileBytes,
                  first.bufferOffset, (first.bufferOffset + first.lineLength), first.lineLength, first.isEndOfFile, first.isIncomplete, first.isTruncated,
                  last.fileOffset, last.nextOffset(), last.fileBytes,
                  last.bufferOffset, (last.bufferOffset + last.lineLength), last.lineLength, last.isEndOfFile, last.isIncomplete, last.isTruncated);
    }
  }
  return addedLines;
}

// Set error message
template <typename CharT>
void DataProviderT<CharT>::setError(const std::string& message)
{
  const std::lock_guard lock(_dataMutex);
  _lastError = message;
}

// Explicit instantiations: UTF-8 (Linux GUI, tests) and UTF-16 (Windows GUI)
template class DataProviderT<char>;
template class DataProviderT<wchar_t>;

}  // namespace fview
