/*
 * ------------------------------------------------------------------------
 * 名称：local-movie-service.cpp
 * 说明：输入录像服务的实现，见 local-movie-service.hpp。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：无。
 * ------------------------------------------------------------------------
 */

#include "logic/movie/local-movie-service.hpp"

#include <functional>
#include <utility>

#include "contracts/movie/movie-error.hpp"
#include "contracts/output/screenshot-service.hpp"
#include "contracts/runtime/runtime-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::logic::movie {

using ::ember::i18n::tr;

namespace api = contracts::movie;
namespace rt = contracts::runtime;

namespace {

/** 录像文件的最大字节数。 */
constexpr std::size_t MAX_MOVIE_FILE_BYTES = 256U * 1024U * 1024U;

/** 运行状态里的机型与卡带标识。 */
std::string identityOf(const rt::RuntimeStatusResult& status) {
  if (!status.machine.has_value()) return std::string();
  return *status.machine + ":" + (status.cartridge.has_value() ? status.cartridge->crc32All : status.romLabel.value_or(std::string()));
}

/** 把运行与调试输出的错误码转成 movie 模块自己的错误码。 */
api::MovieInfo translateErrors(const std::function<api::MovieInfo()>& action) {
  try {
    return action();
  } catch (const shared::CoreError& error) {
    const std::string code(error.code());
    std::string translated = code;
    if (code == rt::ERROR_NO_CARTRIDGE) translated = api::ERROR_NO_MACHINE;
    else if (code == rt::ERROR_NOT_POWERED) translated = api::ERROR_NOT_POWERED;
    else if (code == rt::ERROR_STATE_UNSUPPORTED) translated = api::ERROR_STATE_UNSUPPORTED;
    else if (code == rt::ERROR_STATE_INCOMPATIBLE) translated = api::ERROR_STATE_INCOMPATIBLE;
    else if (code == contracts::output::ERROR_INVALID_FILE_NAME) translated = api::ERROR_INVALID_FILE_NAME;
    else if (code == contracts::output::ERROR_FILE_NOT_FOUND) translated = api::ERROR_FILE_NOT_FOUND;
    else if (code == contracts::output::ERROR_FILE_FAILED) translated = api::ERROR_FILE_FAILED;
    if (translated == code) throw;
    throw shared::CoreError(translated, error.what());
  }
}

}  // namespace

LocalMovieService::LocalMovieService(std::shared_ptr<rt::RuntimeService> runtime, std::shared_ptr<api::MovieCodec> codec,
                                     std::shared_ptr<api::MovieFileStore> files, std::shared_ptr<contracts::output::DebugFileWriter> output,
                                     std::shared_ptr<platform::EventSink> events)
    : runtime_(std::move(runtime)), codec_(std::move(codec)), files_(std::move(files)), output_(std::move(output)), events_(std::move(events)) {}

void LocalMovieService::notifyChanged() { events_->publish(api::MOVIE_CHANGED_EVENT, nlohmann::json::object()); }

api::MovieInfo LocalMovieService::report() {
  const rt::MovieStatus status = runtime_->movieStatus();
  api::MovieInfo report;
  report.mode = "idle";
  report.frame = static_cast<std::int64_t>(status.frame);
  std::lock_guard lock(mutex_);
  report.stored = movie_.has_value();
  if (status.mode == rt::MovieMode::Recording) {
    report.mode = "recording";
    report.events = static_cast<std::int64_t>(status.events);
  } else if (status.mode == rt::MovieMode::Playing) {
    report.mode = "playing";
    report.events = static_cast<std::int64_t>(status.events);
    report.frames = static_cast<std::int64_t>(status.length);
  } else if (movie_.has_value()) {
    report.events = static_cast<std::int64_t>(movie_->events.size());
    report.frames = static_cast<std::int64_t>(movie_->frames);
  }
  return report;
}

std::string LocalMovieService::currentIdentity() { return identityOf(runtime_->status()); }

api::MovieInfo LocalMovieService::record(bool restart) {
  return translateErrors([&] {
    if (restart) runtime_->reset(rt::ResetKind::Hard);
    auto initial = runtime_->startMovieRecording();
    const std::string identity = currentIdentity();
    {
      std::lock_guard lock(mutex_);
      pendingState_ = std::move(initial);
      pendingIdentity_ = identity;
    }
    notifyChanged();
    return report();
  });
}

api::MovieInfo LocalMovieService::stop() {
  return translateErrors([&] {
    const rt::MovieStatus status = runtime_->movieStatus();
    if (status.mode == rt::MovieMode::Idle) throw shared::CoreError(api::ERROR_NO_MOVIE, tr("没有在录制，也没有在回放"));
    if (status.mode == rt::MovieMode::Recording) {
      std::optional<rt::MovieData> data = runtime_->stopMovieRecording();
      std::lock_guard lock(mutex_);
      if (data.has_value()) {
        data->initialState = std::move(pendingState_);
        data->identity = std::move(pendingIdentity_);
        movie_ = std::move(data);
      }
      pendingState_.reset();
      pendingIdentity_.clear();
    } else {
      runtime_->stopMoviePlayback();
    }
    notifyChanged();
    return report();
  });
}

api::MovieInfo LocalMovieService::play(bool restart) {
  return translateErrors([&] {
    rt::MovieData data;
    {
      std::lock_guard lock(mutex_);
      if (!movie_.has_value()) throw shared::CoreError(api::ERROR_NO_MOVIE, tr("内存里没有录像：先录一段，或打开一个录像文件"));
      data = *movie_;
    }
    if (restart) runtime_->reset(rt::ResetKind::Hard);
    if (data.initialState.has_value()) {
      if (runtime_->status().machine.has_value() && currentIdentity() != data.identity) {
        throw shared::CoreError(api::ERROR_INCOMPATIBLE, tr("录像属于另一个机型或卡带，不能在这台主机上回放"));
      }
      runtime_->importState(*data.initialState);
      data.initialState.reset();
      data.identity.clear();
    }
    runtime_->startMoviePlayback(std::move(data));
    notifyChanged();
    return report();
  });
}

api::MovieInfo LocalMovieService::status() { return report(); }

api::MovieInfo LocalMovieService::save(const std::string& fileName) {
  return translateErrors([&] {
    std::optional<rt::MovieData> data;
    {
      std::lock_guard lock(mutex_);
      if (movie_.has_value()) data = *movie_;
    }
    if (!data.has_value()) throw shared::CoreError(api::ERROR_NO_MOVIE, tr("内存里没有录像：先录一段，或打开一个录像文件"));
    output_->validateName(fileName);
    const std::string path = output_->writeBytes(fileName, codec_->encode(*data));
    api::MovieInfo result = report();
    result.file = path;
    return result;
  });
}

api::MovieInfo LocalMovieService::load(const std::string& fileName) {
  return translateErrors([&] {
    output_->validateName(fileName);
    rt::MovieData data = codec_->decode(output_->readBytes(fileName, MAX_MOVIE_FILE_BYTES));
    {
      std::lock_guard lock(mutex_);
      movie_ = std::move(data);
    }
    notifyChanged();
    return report();
  });
}

api::MovieInfo LocalMovieService::importFile(const std::string& path) {
  return translateErrors([&] {
    rt::MovieData data = codec_->decode(files_->read(path, MAX_MOVIE_FILE_BYTES));
    {
      std::lock_guard lock(mutex_);
      movie_ = std::move(data);
    }
    api::MovieInfo result = report();
    result.file = path;
    notifyChanged();
    return result;
  });
}

api::MovieInfo LocalMovieService::exportFile(const std::string& path) {
  return translateErrors([&] {
    std::optional<rt::MovieData> data;
    {
      std::lock_guard lock(mutex_);
      if (movie_.has_value()) data = *movie_;
    }
    if (!data.has_value()) throw shared::CoreError(api::ERROR_NO_MOVIE, tr("内存里没有录像：先录一段，或打开一个录像文件"));
    files_->write(path, codec_->encode(*data));
    api::MovieInfo result = report();
    result.file = path;
    return result;
  });
}

}  // namespace ember::logic::movie
