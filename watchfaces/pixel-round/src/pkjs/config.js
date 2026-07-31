module.exports = [
  {
    type: 'heading',
    defaultValue: 'Pixel Round Settings',
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Complications',
      },
      {
        type: 'select',
        messageKey: 'leftSlotType',
        label: 'Left slot',
        defaultValue: '1',
        options: [
          { label: 'None', value: '0' },
          { label: 'Heart rate', value: '1' },
          { label: 'Steps', value: '2' },
          { label: 'Battery', value: '3' },
        ],
      },
      {
        type: 'select',
        messageKey: 'bottomSlotType',
        label: 'Bottom slot',
        defaultValue: '3',
        options: [
          { label: 'None', value: '0' },
          { label: 'Heart rate', value: '1' },
          { label: 'Steps', value: '2' },
          { label: 'Battery', value: '3' },
        ],
      },
    ],
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Appearance',
      },
      {
        type: 'select',
        messageKey: 'themeMode',
        label: 'Theme preset',
        defaultValue: 'dark',
        options: [
          { label: 'Dark', value: 'dark' },
          { label: 'Light', value: 'light' },
        ],
      },
      {
        type: 'color',
        messageKey: 'colorBackground',
        label: 'Background color',
        defaultValue: '000000',
      },
      {
        type: 'color',
        messageKey: 'colorText',
        label: 'Text color',
        defaultValue: 'AAAAFF',
      },
      {
        type: 'color',
        messageKey: 'colorAccent',
        label: 'Accent color',
        defaultValue: '00FFFF',
      },
    ],
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Weather',
      },
      {
        type: 'toggle',
        messageKey: 'showWeather',
        label: 'Show weather',
        defaultValue: true,
      },
      {
        type: 'toggle',
        messageKey: 'weatherUseFahrenheit',
        label: 'Use Fahrenheit',
        defaultValue: false,
      },
    ],
  },
  {
    type: 'submit',
    defaultValue: 'Save Settings',
  },
];
