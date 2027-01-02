// The page's icons: lines on a square of 24, in the colour of the text around them.
const SVG = 'http://www.w3.org/2000/svg';

const MICROPHONE = 'M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3Z M6 11a6 6 0 0 0 12 0 M12 17v4';
const HEADPHONES =
  'M4 15v-3a8 8 0 0 1 16 0v3 M4 14h2.5a1 1 0 0 1 1 1v4a1 1 0 0 1-1 1H6a2 2 0 0 1-2-2Z M20 14h-2.5a1 1 0 0 0-1 1v4a1 1 0 0 0 1 1h.5a2 2 0 0 0 2-2Z';
const CAMERA = 'M5 6h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2Z M15 11l6-3.5v9L15 13';
const STROKE = ' M4 3l17 18';
const LINES = {
  microphone: MICROPHONE,
  microphoneOff: MICROPHONE + STROKE,
  headphones: HEADPHONES,
  headphonesOff: HEADPHONES + STROKE,
  camera: CAMERA,
  cameraOff: CAMERA + STROKE,
  settings:
    'M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6Z M9.9 5.3L10.2 2.6L13.8 2.6L14.1 5.3L15.3 5.8L17.4 4.1L19.9 6.6L18.2 8.7L18.7 9.9L21.4 10.2L21.4 13.8L18.7 14.1L18.2 15.3L19.9 17.4L17.4 19.9L15.3 18.2L14.1 18.7L13.8 21.4L10.2 21.4L9.9 18.7L8.7 18.2L6.6 19.9L4.1 17.4L5.8 15.3L5.3 14.1L2.6 13.8L2.6 10.2L5.3 9.9L5.8 8.7L4.1 6.6L6.6 4.1L8.7 5.8Z',
  copy: 'M9 9h11v11H9Z M15 9V4H4v11h5',
  edit: 'M4 20l1-4.5L16.5 4l3.5 3.5L8.5 19Z M14 6.5l3.5 3.5',
  bin: 'M4 6.5h16 M9 6.5V4h6v2.5 M6 6.5l1 13.5h10l1-13.5 M10 10.5v6 M14 10.5v6',
  plus: 'M12 5v14 M5 12h14',
  invite:
    'M10 4a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7Z M3.5 20v-1.5a4.5 4.5 0 0 1 4.5-4.5h4a4.5 4.5 0 0 1 4.5 4.5V20 M19 7v6 M16 10h6',
  switch: 'M4 8h15 M15.5 4.5L19 8l-3.5 3.5 M20 16H5 M8.5 12.5L5 16l3.5 3.5',
  hangUp:
    'M12 9c-3.4 0-6.4 1.1-8.5 3.1c-.6.6-1 1.4-1 2.3v1.4a1 1 0 0 0 1.2 1l3.5-.7a1 1 0 0 0 .8-1v-2.2a13 13 0 0 1 8 0v2.2a1 1 0 0 0 .8 1l3.5.7a1 1 0 0 0 1.2-1v-1.4c0-.9-.4-1.7-1-2.3C18.4 10.1 15.4 9 12 9Z',
  sliders: 'M4 7h9 M17 7h3 M15 5v4 M4 17h3 M11 17h9 M9 15v4',
  volume: 'M4 9.5h3.5L12 5.5v13l-4.5-4H4Z M15.5 9a4.5 4.5 0 0 1 0 6 M18 6.5a8 8 0 0 1 0 11',
};

export function icon(name) {
  const node = document.createElementNS(SVG, 'svg');
  const lines = document.createElementNS(SVG, 'path');
  lines.setAttribute('d', LINES[name]);
  for (const [key, value] of [['class', 'icon'], ['viewBox', '0 0 24 24'], ['aria-hidden', 'true']])
    node.setAttribute(key, value);
  node.append(lines);
  return node;
}
