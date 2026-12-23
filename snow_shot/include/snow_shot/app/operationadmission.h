#ifndef SNOW_SHOT_APP_OPERATIONADMISSION_H
#define SNOW_SHOT_APP_OPERATIONADMISSION_H

#include <cstdint>

namespace snow_shot::app {
enum class ApplicationOperation { Restart, UpdateRequest, UpdateHandoff, Relocation, Store };
enum class OperationBlocker : std::uint32_t {
    None = 0,
    Suspended = 1u << 0,
    Storage = 1u << 1,
    Updater = 1u << 2,
    Capture = 1u << 3,
    DirectCapture = 1u << 4,
    Editors = 1u << 5,
    Ocr = 1u << 6,
    Diagnostics = 1u << 7,
    Export = 1u << 8,
    Interaction = 1u << 9
};
struct OperationFacts {
    bool suspended = false;
    bool storageChanging = false;
    bool updaterUnavailableOrApplying = false;
    bool captureBusy = false;
    bool directCaptureBusy = false;
    bool unsavedEditors = false;
    bool ocrBusy = false;
    bool diagnosticsBusy = false;
    bool exports = false;
    bool globalCanvas = false;
    bool pinOrToolbarInteraction = false;
};
struct OperationAdmission {
    std::uint32_t blockers = 0;
    [[nodiscard]] bool allowed() const {
        return blockers == 0;
    }
    [[nodiscard]] bool contains(OperationBlocker blocker) const {
        return (blockers & static_cast<std::uint32_t>(blocker)) != 0;
    }
};
// Inspection is a snapshot, never a reservation. Flush/checkpoint and final rechecks belong to
// the transaction owner. Different operations deliberately protect different resource sets.
[[nodiscard]] inline OperationAdmission inspectOperation(ApplicationOperation operation,
                                                         const OperationFacts& facts) {
    OperationAdmission result;
    const auto block = [&](bool condition, OperationBlocker reason) {
        if (condition)
            result.blockers |= static_cast<std::uint32_t>(reason);
    };
    const bool restartOrRelocation =
        operation == ApplicationOperation::Restart || operation == ApplicationOperation::Relocation;
    const bool store = operation == ApplicationOperation::Store;
    const bool relocation = operation == ApplicationOperation::Relocation;
    const bool handoff = operation == ApplicationOperation::UpdateHandoff;
    // A reported pause belongs to a competing transition. Post-pause handoff validation
    // excludes only its own acquired reservation when collecting these live facts.
    block((restartOrRelocation || handoff || store) && facts.suspended,
          OperationBlocker::Suspended);
    block((restartOrRelocation || store || handoff) && facts.storageChanging,
          OperationBlocker::Storage);
    block(restartOrRelocation && facts.updaterUnavailableOrApplying, OperationBlocker::Updater);
    block(facts.captureBusy, OperationBlocker::Capture);
    block(facts.directCaptureBusy, OperationBlocker::DirectCapture);
    block((restartOrRelocation || handoff) && facts.unsavedEditors, OperationBlocker::Editors);
    block((relocation || store) && facts.ocrBusy, OperationBlocker::Ocr);
    block((relocation || store) && facts.diagnosticsBusy, OperationBlocker::Diagnostics);
    block((relocation || store) && facts.exports, OperationBlocker::Export);
    block(store && (facts.pinOrToolbarInteraction || facts.globalCanvas),
          OperationBlocker::Interaction);
    return result;
}
} // namespace snow_shot::app
#endif
