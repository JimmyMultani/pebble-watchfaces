// Theme presets are a config-page convenience only -- picking "Dark" or
// "Light" just fills in the three color pickers below with sensible
// defaults. The watch only ever reads the three color values themselves
// (see main.c); themeMode isn't consumed there.
var THEME_PRESETS = {
  dark: { colorBackground: '000000', colorText: 'AAAAFF', colorAccent: '00FFFF' },
  light: { colorBackground: 'FFFFFF', colorText: '000000', colorAccent: '0055AA' },
};

module.exports = function () {
  var clayConfig = this;

  function applyThemePreset() {
    var preset = THEME_PRESETS[this.get()];
    if (!preset) return;
    clayConfig.getItemByMessageKey('colorBackground').set(preset.colorBackground);
    clayConfig.getItemByMessageKey('colorText').set(preset.colorText);
    clayConfig.getItemByMessageKey('colorAccent').set(preset.colorAccent);
  }

  clayConfig.on(clayConfig.EVENTS.AFTER_BUILD, function () {
    clayConfig.getItemByMessageKey('themeMode').on('change', applyThemePreset);
  });
};
