#include "ScriptPlayback.h"
#include "StudioBridge.h"

#include <chrono>
#include <cmath>
#include <locale>
#include <numbers>
#include <sstream>
#include <utility>

namespace studio::land {
namespace {
bool ParseParameter(const std::string& text, float& value) {
    if (text.find_first_not_of("0123456789+-.eE") != text.npos)
        return false;
    // Use a decimal point even on systems with a decimal comma, including older Apple standard libraries.
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    if (!(input >> value) || !input.eof() || !std::isfinite(value))
        return false;
    // Some libraries silently round very small inputs to zero. A zero mantissa is still valid.
    return value != 0 || text.find_first_of("123456789") >= text.find_first_of("eE");
}
}  // namespace

std::optional<CameraFrame> PreviewCamera(const challenge::PreviewFrame& pose, float aspect) {
    auto forward = pose.focus - pose.eye;
    const auto distance = sdk::SquaredLength(forward);
    if (!std::isfinite(distance) || distance < 1e-8f || !std::isfinite(aspect) || aspect <= 0 || !std::isfinite(pose.roll) ||
        !(pose.lens > 0 && pose.lens < std::numbers::pi_v<float>))
        return {};
    sdk::Normalize(forward);
    auto right = Point{0, 1, 0} ^ forward;
    if (sdk::SquaredLength(right) < 1e-8f)
        right = Point{0, 0, -1} ^ forward;
    sdk::Normalize(right);
    const auto up = forward ^ right;
    const float c = std::cos(pose.roll), s = std::sin(pose.roll);
    const float sy = 1.f / std::tan(pose.lens * .5f);
    if (!std::isfinite(sy / aspect))
        return {};
    return CameraFrame{pose.eye, 1.f, right * c + up * s, sy / aspect, up * c - right * s, sy, forward, 0.45f, 20000.f};
}

void ScriptPlayback::Request(std::string text, challenge::Span selection, const challenge::PreviewFrame& initial) {
    if (Pending())
        return;
    Stop();
    initial_ = initial;
    cancelled_ = false;
    try {
        pending_ = std::async(std::launch::async, [text = std::move(text), selection] { return challenge::PreparePreview(text, selection); });
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void ScriptPlayback::Update(double seconds) {
    if (Pending()) {
        if (pending_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            auto result = pending_.get();
            if (cancelled_)
                return;
            run_ = std::move(result);
            if (!run_.Error().empty())
                return;
            input_ = !run_.Parameters().empty();
            if (!input_)
                Play();
        } catch (const std::exception& e) {
            if (!cancelled_)
                error_ = e.what();
        }
    } else if (active_ && !paused_) {
        run_.Advance(seconds);
        if (!run_.Error().empty())
            active_ = false;
    }
}

void ScriptPlayback::Stop() {
    if (cancelled_ && !active_ && !input_)
        return;
    cancelled_ = true;
    active_ = paused_ = input_ = false;
    error_.clear();
    values_.clear();
    run_ = {};
}

bool ScriptPlayback::UsesEditorCamera(const challenge::PreviewFrame& frame) const {
    return sdk::SquaredLength(frame.eye - initial_.eye) == 0 && sdk::SquaredLength(frame.focus - initial_.focus) == 0 && frame.lens == initial_.lens;
}

bool ScriptPlayback::Play(const std::vector<std::string>& arguments) {
    if (run_.Name().empty() || !run_.Error().empty())
        return false;
    error_.clear();
    if (input_ || !arguments.empty()) {
        std::vector<float> values;
        for (const auto& arg : arguments) {
            float value{};
            if (!ParseParameter(arg, value)) {
                error_ = "Enter a finite number for every parameter.";
                return false;
            }
            values.push_back(value);
        }
        if (values.size() != run_.Parameters().size()) {
            error_ = "Supply every script parameter.";
            return false;
        }
        values_ = std::move(values);
    }
    input_ = paused_ = false;
    run_.Start(initial_, values_);
    active_ = run_.Error().empty();
    return active_;
}
}  // namespace studio::land
