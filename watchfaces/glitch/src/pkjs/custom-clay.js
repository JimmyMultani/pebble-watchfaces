// Clay's build tooling only embeds the literal function body of
// `module.exports = function () {...}` into the generated config page --
// any `var`/`function` declared at this file's top level (outside that
// function) is silently absent from the bundled page and throws
// "X is not defined" the instant it's referenced at runtime, inside a
// swallowed event-handler callback with no visible error in the UI.
// Confirmed by extracting a real `pebble emu-app-config` session's
// generated page and grepping it: neither this constant's contents nor
// SLOT_MESSAGE_KEYS/SLOT_NONE_VALUE below were present anywhere in the
// bundle when they lived up here. Everything referenced by the exported
// function must be declared *inside* it instead.
module.exports = function () {
  var clayConfig = this;

  // Theme presets are a config-page convenience only -- picking "Dark" or
  // "Light" just fills in the three color pickers below with sensible
  // defaults. The watch only ever reads the three color values themselves
  // (see main.c); themeMode isn't consumed there.
  var THEME_PRESETS = {
    dark: { colorBackground: '000000', colorText: 'AAAAFF', colorAccent: '00FFFF' },
    light: { colorBackground: 'FFFFFF', colorText: '000000', colorAccent: '0055AA' },
  };

  // The 4 complication slot selects (see config.js's SLOT_OPTIONS) -- '0'
  // is None, which never conflicts with anything.
  var SLOT_MESSAGE_KEYS = ['topSlotType', 'bottomSlotType', 'leftSlotType', 'rightSlotType'];
  var SLOT_NONE_VALUE = '0';

  function applyThemePreset() {
    var preset = THEME_PRESETS[this.get()];
    if (!preset) return;
    clayConfig.getItemByMessageKey('colorBackground').set(preset.colorBackground);
    clayConfig.getItemByMessageKey('colorText').set(preset.colorText);
    clayConfig.getItemByMessageKey('colorAccent').set(preset.colorAccent);
  }

  // Keeps each complication assigned to at most one slot: when a slot picks
  // a value another slot already holds, the other slot flips to None rather
  // than blocking the change -- so the 4 pickers can never disagree with
  // each other after any single edit. Only ever clears *other* slots to
  // None, so this can't cascade back into re-triggering itself.
  function preventDuplicateSlot(changedKey) {
    var value = clayConfig.getItemByMessageKey(changedKey).get();
    if (value === SLOT_NONE_VALUE) return;

    SLOT_MESSAGE_KEYS.forEach(function (key) {
      if (key === changedKey) return;
      var item = clayConfig.getItemByMessageKey(key);
      if (item.get() === value) {
        item.set(SLOT_NONE_VALUE);
      }
    });
  }

  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    clayConfig.getItemByMessageKey('themeMode').on('change', applyThemePreset);
    SLOT_MESSAGE_KEYS.forEach(function (key) {
      clayConfig.getItemByMessageKey(key).on('change', function () {
        preventDuplicateSlot(key);
      });
    });
  });
};
