from pathlib import Path

root = Path(__file__).resolve().parents[1]
base = (root / 'snow_shot/src/presentation/settings/settingscatalog.cpp').read_text(encoding='utf-8')
edition = (root / 'snow_shot/include/snow_shot/app/edition.h').read_text(encoding='utf-8')
actions = (root / 'snow_shot/include/snow_shot/presentation/globalactiontraits.h').read_text(encoding='utf-8')

# These identifiers must not be exposed by the basic product settings catalog.
for forbidden in (
    'u"screenshot-history"',
    'u"global-mouse"',
    'u"mouse-operations"',
    'u"connections-services"',
    'QStringLiteral("nav.account")',
    'QStringLiteral("nav.connections-services")',
    'QStringLiteral("nav.mouse-operations")',
    'QStringLiteral("screen-recording.encoder")',
    'QStringLiteral("screen-recording.video-quality")',
    'QStringLiteral("screen-recording.audio-quality")',
    'QStringLiteral("screen-recording.encoding-preset")',
    'QStringLiteral("screen-recording.export-encoding-preset")',
    'QStringLiteral("screen-recording.api-mode")',
):
    assert forbidden not in base, forbidden

assert '#define SNOW_SHOT_ENABLE_TEXT_TRANSLATION 0' in edition
assert '#define SNOW_SHOT_ENABLE_API_CONFIGURATION 0' in edition
assert '#define SNOW_SHOT_ENABLE_EXTENDED_FEATURES 0' in edition
for action in ('ScreenshotDelay', 'ScreenshotScrolling', 'OpenCaptureHistory', 'RadialMenu',
               'ToggleGlobalMouse', 'StitchSelectedImages', 'SplitSelectedImages',
               'EditSelectedImages', 'CompressSelectedImages'):
    assert f'action == Action::{action}' in actions, action

print('basic product surface contract: PASS')
