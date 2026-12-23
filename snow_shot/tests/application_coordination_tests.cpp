#include "snow_shot/app/applicationinputguard.h"
#include "snow_shot/app/operationadmission.h"
#include "snow_shot/app/quiescencesession.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void verifyAdmissionMatrix() {
    using namespace snow_shot::app;
    // Columns follow the operation-specific product policy, independently of the
    // predicate implementation. Setting one fact must produce exactly the listed reason.
    constexpr std::array operations{ApplicationOperation::Restart,
                                    ApplicationOperation::UpdateRequest,
                                    ApplicationOperation::UpdateHandoff,
                                    ApplicationOperation::Relocation, ApplicationOperation::Store};
    using B = OperationBlocker;
    struct Row {
        bool OperationFacts::* fact;
        std::array<B, operations.size()> reasons;
    };
    const std::array rows{
        Row{&OperationFacts::suspended,
            {B::Suspended, B::None, B::Suspended, B::Suspended, B::Suspended}},
        Row{&OperationFacts::storageChanging,
            {B::Storage, B::None, B::Storage, B::Storage, B::Storage}},
        Row{&OperationFacts::updaterUnavailableOrApplying,
            {B::Updater, B::None, B::None, B::Updater, B::None}},
        Row{&OperationFacts::captureBusy,
            {B::Capture, B::Capture, B::Capture, B::Capture, B::Capture}},
        Row{&OperationFacts::directCaptureBusy,
            {B::DirectCapture, B::DirectCapture, B::DirectCapture, B::DirectCapture,
             B::DirectCapture}},
        Row{&OperationFacts::unsavedEditors,
            {B::Editors, B::None, B::Editors, B::Editors, B::None}},
        Row{&OperationFacts::ocrBusy, {B::None, B::None, B::None, B::Ocr, B::Ocr}},
        Row{&OperationFacts::diagnosticsBusy,
            {B::None, B::None, B::None, B::Diagnostics, B::Diagnostics}},
        Row{&OperationFacts::exports, {B::None, B::None, B::None, B::Export, B::Export}},
        Row{&OperationFacts::globalCanvas, {B::None, B::None, B::None, B::None, B::Interaction}},
        Row{&OperationFacts::pinOrToolbarInteraction,
            {B::None, B::None, B::None, B::None, B::Interaction}}};
    for (size_t column = 0; column != operations.size(); ++column) {
        require(inspectOperation(operations[column], {}).allowed(), "empty facts permit operation");
        std::uint32_t combined = 0;
        OperationFacts all;
        for (const auto& row : rows) {
            OperationFacts facts;
            facts.*(row.fact) = true;
            all.*(row.fact) = true;
            const auto expected = static_cast<std::uint32_t>(row.reasons[column]);
            const auto actual = inspectOperation(operations[column], facts);
            require(actual.blockers == expected && actual.allowed() == (expected == 0),
                    "each resource fact preserves every operation's exact admission policy");
            combined |= expected;
        }
        require(inspectOperation(operations[column], all).blockers == combined,
                "simultaneous blockers remain visible without short-circuit loss");
    }
    OperationFacts facts;
    facts.unsavedEditors = true;
    require(!inspectOperation(ApplicationOperation::Restart, facts).allowed() &&
                !inspectOperation(ApplicationOperation::Relocation, facts).allowed() &&
                inspectOperation(ApplicationOperation::UpdateRequest, facts).allowed(),
            "restart snapshot veto remains distinct from asynchronous update review");
    facts = {};
    facts.captureBusy = true;
    require(!inspectOperation(ApplicationOperation::Store, facts).allowed() &&
                !inspectOperation(ApplicationOperation::UpdateRequest, facts).allowed(),
            "capture admission blocks competing application transitions");
    facts = {};
    facts.directCaptureBusy = true;
    require(!inspectOperation(ApplicationOperation::UpdateHandoff, facts).allowed(),
            "final admission sees new direct-capture work instead of an earlier snapshot");
    facts = {};
    require(inspectOperation(ApplicationOperation::UpdateRequest, facts).allowed(),
            "initial update request may proceed without an editor owner");
}
} // namespace

int main() {
    using namespace snow_shot::app;
    ApplicationInputGuard input(nullptr);
    input.active = true;
    QEvent quit(QEvent::Quit);
    require(input.eventFilter(nullptr, &quit) && !quit.isAccepted(),
            "reversible pause blocks ordinary quit before helper commitment");
    input.active = false;
    require(!input.eventFilter(nullptr, &quit),
            "committed handoff must retire the input filter before terminal Quit");
    std::vector<int> released;
    {
        QuiescenceSession pause;
        pause.acquired([&] { released.push_back(1); });
        pause.acquired([&] { released.push_back(2); });
        pause.restore();
        pause.restore();
    }
    require(released == std::vector<int>({2, 1}),
            "partial preparation releases acquired participants in reverse order exactly once");
    {
        QuiescenceSession pause;
        pause.acquired([&] { released.push_back(3); });
        pause.commit();
    }
    require(released.size() == 2, "committed handoff never reopens admission during destruction");
    verifyAdmissionMatrix();
    return EXIT_SUCCESS;
}
