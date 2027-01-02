#pragma once

#include "challenge/MapPreview.h"
#include "rendering/Camera.h"

#include <future>
#include <optional>
#include <string>
#include <vector>

namespace studio::land {
std::optional<CameraFrame> PreviewCamera(const challenge::PreviewFrame& pose, float aspect);

class ScriptPlayback {
public:
    void Request(std::string text, challenge::Span selection, const challenge::PreviewFrame& initial);
    void Update(double seconds);
    void Stop();
    bool Play(const std::vector<std::string>& arguments = {});
    bool UsesEditorCamera(const challenge::PreviewFrame& frame) const;
    void Pause() { paused_ = !paused_; }
    bool Pending() const { return pending_.valid(); }
    bool Active() const { return active_; }
    bool Paused() const { return paused_; }
    bool NeedsInput() const { return input_; }
    const challenge::MapPreview& Run() const { return run_; }
    const std::string& Error() const { return error_.empty() ? run_.Error() : error_; }

private:
    std::future<challenge::MapPreview> pending_;
    challenge::MapPreview run_;
    challenge::PreviewFrame initial_;
    std::vector<float> values_;
    std::string error_;
    bool active_{}, paused_{}, cancelled_{}, input_{};
};
}  // namespace studio::land
