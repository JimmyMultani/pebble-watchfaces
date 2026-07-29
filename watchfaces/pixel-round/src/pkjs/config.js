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
        type: 'toggle',
        messageKey: 'showSteps',
        label: 'Show step count',
        defaultValue: true,
      },
      {
        type: 'toggle',
        messageKey: 'showHeartRate',
        label: 'Show heart rate',
        defaultValue: false,
      },
      {
        type: 'toggle',
        messageKey: 'showBattery',
        label: 'Show battery level',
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
