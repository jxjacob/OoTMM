import { bufReadU16BE, bufReadU32BE, bufWriteU16BE, bufWriteU32BE } from '../util/buffer';

export function buildFormInteractions(player: Uint8Array, keep: Uint8Array, code: Uint8Array) {
  const forms = [
    { index: 3, doors: [0xe280, 0xe288] }, 
    { index: 1, doors: [0xe1b8, 0xe1c0], blockedItems: [0x11] },
    { index: 2, doors: [0xe3c8, 0xe3d0] }, 
    { index: 0, doors: [0xd578, 0xd588] }, 
  ];
  const itemColumns = [
    [0x00, 0x08], [0x01, 0x09], [0x02, 0x06], [0x03, 0x01], [0x04, 0x02], 
    [0x06, 0x0b], [0x07, 0x00], [0x08, 0x00], [0x09, 0x07], 
    [0x0a, 0x0f], [0x0b, 0x11], [0x0c, 0x03], [0x0f, 0x0e], [0x10, 0x0a], [0x12, 0x04],
    [0x14, 0x12], [0x15, 0x13], [0x16, 0x14], [0x17, 0x15], [0x18, 0x16],
    [0x19, 0x1a], [0x1a, 0x18], [0x1b, 0x12], [0x1c, 0x1c], [0x1d, 0x1b],
    [0x1e, 0x1e], [0x1f, 0x19], [0x20, 0x1d], 
    [0x21, 0x28], [0x22, 0x28], [0x23, 0x2f], 
    [0x24, 0x3a], [0x27, 0x39], [0x2b, 0x36], 
    [0x25, 0x45], [0x26, 0x41], [0x28, 0x3a], [0x29, 0x3a], [0x2a, 0x45], 
    ...Array.from({ length: 11 }, (_, i) => [0x2d + i, 0x28]), 
    [0x38, 0x4a], [0x39, 0x4b], [0x3a, 0x4c], 
    [0x9c, 0x47], [0x9d, 0x45], [0x9e, 0x43], 
    [0x9f, 0x23], [0xa0, 0x25], [0xa1, 0x22], [0xa2, 0x24],
    [0xa3, 0x17], [0xa4, 0x1f], [0xa5, 0x20], [0xa6, 0x21],
    [0xa7, 0x0c], [0xa8, 0x10], 
    [0xaa, 0x32], [0xab, 0x33], [0xac, 0x34], [0xad, 0x35], 
  ];
  const restrictions = code.subarray(0x11c950, 0x11c950 + 5 * 0x72);
  if (restrictions.length !== 5 * 0x72 || restrictions.some(value => value > 1) ||
      restrictions[0x12] !== 1 || restrictions[0x72] !== 1 || restrictions[3 * 0x72 + 9] !== 1)
    throw new Error('Invalid MM player form item restrictions');
  const bytes = new Uint8Array(forms.length * 0x180);
  forms.forEach(({ index, doors, blockedItems = [] }, i) => {
    const properties = 0x2dfa8 + index * 0xdc;
    const dest = i * 0x180;
    bytes.set(player.subarray(properties, properties + 0x92), dest);
    const offsets = [0xa0, ...Array.from({ length: 12 }, (_, j) => 0xac + j * 4)];
    const headers = offsets.map(offset => {
      const ptr = bufReadU32BE(player, properties + offset);
      if ((ptr >>> 24) !== 4)
        throw new Error('Invalid MM player interaction animation');
      return ptr & 0xffffff;
    });
    [...headers, ...doors].forEach((offset, j) => {
      const frameCount = bufReadU16BE(keep, offset);
      const address = bufReadU32BE(keep, offset + 4);
      if (!frameCount || (address >>> 24) !== 7)
        throw new Error('Invalid MM interaction frame data');
      const dst = dest + 0x98 + j * 8;
      bufWriteU16BE(bytes, dst, frameCount);
      bufWriteU16BE(bytes, dst + 2, 0x86);
      bufWriteU32BE(bytes, dst + 4, 0x08000000 | (address & 0xffffff));
    });
    const boots = [3, 6, 4, 0][i];
    const submerged = [3, 7, 6, 0][i];
    for (const [water, row] of [boots, submerged].entries()) {
      const start = 0x11a354 + row * 36;
      bytes.set(code.subarray(start, start + 36), dest + 0x110 + water * 36);
    }
    for (const item of [0x05, 0x0d, 0x0e, 0x13, ...blockedItems]) {
      bytes[dest + 0x158 + (item >>> 3)] |= 1 << (item & 7);
    }
    for (const [ootItem, mmItem] of itemColumns) {
      if (!restrictions[index * 0x72 + mmItem])
        bytes[dest + 0x158 + (ootItem >>> 3)] |= 1 << (ootItem & 7);
    }
  });
  return bytes;
}
