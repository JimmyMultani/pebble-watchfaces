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
        type: 'select',
        messageKey: 'weatherProviderId',
        label: 'Weather provider',
        defaultValue: 'openweathermap',
        options: [{ label: 'OpenWeatherMap', value: 'openweathermap' }],
      },
      {
        type: 'input',
        messageKey: 'weatherApiKey',
        label: 'OpenWeatherMap API key',
        defaultValue: '',
        attributes: {
          placeholder: 'API key',
        },
      },
      {
        type: 'select',
        messageKey: 'weatherUnits',
        label: 'Units',
        defaultValue: 'metric',
        options: [
          { label: 'Celsius', value: 'metric' },
          { label: 'Fahrenheit', value: 'imperial' },
        ],
      },
      {
        type: 'input',
        messageKey: 'weatherRefreshMinutes',
        label: 'Refresh interval (minutes)',
        defaultValue: '30',
        attributes: {
          type: 'number',
          min: 5,
          max: 180,
        },
      },
    ],
  },
  {
    type: 'submit',
    defaultValue: 'Save Settings',
  },
];
