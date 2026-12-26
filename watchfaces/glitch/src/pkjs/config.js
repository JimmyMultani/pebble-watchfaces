// Shared by all 4 slot selects below -- values match the SlotType enum in
// main.c exactly, since Clay's `select` sends its value as a plain string
// and main.c parses it with atoi() (see @rebble/clay's README on `select`
// never coercing to a number, unlike `slider`/numeric `input`).
var SLOT_OPTIONS = [
  { label: 'None', value: '0' },
  { label: 'Heart rate', value: '1' },
  { label: 'Steps', value: '2' },
  { label: 'Battery', value: '3' },
  { label: 'Date', value: '4' },
  { label: 'Weather', value: '5' },
  { label: 'Feels like', value: '6' },
  { label: 'Sunrise/sunset', value: '7' },
  { label: 'High/low', value: '8' },
];

module.exports = [
  {
    type: 'heading',
    defaultValue: 'Glitch Settings',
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
        messageKey: 'topSlotType',
        label: 'Top slot',
        defaultValue: '4',
        options: SLOT_OPTIONS,
      },
      {
        type: 'select',
        messageKey: 'bottomSlotType',
        label: 'Bottom slot',
        defaultValue: '3',
        options: SLOT_OPTIONS,
      },
      {
        type: 'select',
        messageKey: 'leftSlotType',
        label: 'Left slot',
        defaultValue: '1',
        options: SLOT_OPTIONS,
      },
      {
        type: 'select',
        messageKey: 'rightSlotType',
        label: 'Right slot',
        defaultValue: '5',
        options: SLOT_OPTIONS,
      },
    ],
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Time',
      },
      {
        type: 'toggle',
        messageKey: 'use24HourTime',
        label: 'Use 24-hour time',
        defaultValue: true,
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
        defaultValue: 'light',
        options: [
          { label: 'Dark', value: 'dark' },
          { label: 'Light', value: 'light' },
        ],
      },
      {
        type: 'color',
        messageKey: 'colorBackground',
        label: 'Background color',
        defaultValue: 'FFFFFF',
      },
      {
        type: 'color',
        messageKey: 'colorText',
        label: 'Text color',
        defaultValue: '000000',
      },
      {
        type: 'color',
        messageKey: 'colorAccent',
        label: 'Accent color',
        defaultValue: '0055AA',
      },
    ],
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Animations',
      },
      {
        type: 'toggle',
        messageKey: 'animationsEnabled',
        label: 'Enable animations',
        defaultValue: true,
      },
      {
        type: 'toggle',
        messageKey: 'pauseAnimationsAsleep',
        label: 'Pause animations while asleep',
        description: 'Saves battery by skipping animations while your watch detects you are asleep.',
        defaultValue: true,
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
        messageKey: 'weatherUseFahrenheit',
        label: 'Use Fahrenheit',
        defaultValue: false,
      },
    ],
  },
  {
    type: 'section',
    items: [
      {
        type: 'heading',
        defaultValue: 'Credits',
      },
      {
        type: 'text',
        defaultValue:
          'Design and digit shapes modeled on ' +
          '<a href="https://github.com/rdnt/m8">M8</a> ' +
          'by Tasos Papalyras (rdnt), ' +
          '<a href="https://github.com/rdnt/m8/blob/main/LICENSE">MIT License</a>.',
      },
    ],
  },
  {
    type: 'submit',
    defaultValue: 'Save Settings',
  },
];
