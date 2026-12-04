import { describe, expect, it } from 'vitest';
import { applyEquipmentOverridesToPreparedOotModel, directEquipmentObject, resolveEquipmentInput } from '../lib/combo/cosmetics/equipment-input';
import { OOT_LINK_ADULT_OFFSETS, OOT_LINK_CHILD_OFFSETS } from '../lib/combo/cosmetics/player-model';

const segment = 0x06000000;
const offset = (address: number) => address & 0xffffff;
const view = (data: Uint8Array) => new DataView(data.buffer, data.byteOffset, data.byteLength);

/* Each manifest part is one triangle. Its X coordinate and width let the
 * assertions distinguish a stock shield landmark, a blade and a marker. */
function playAs(parts: [string, number, number][]) {
  const data = new Uint8Array(0x6200);
  const words = view(data);
  const text = new TextEncoder();
  let manifest = 0x6000;
  const string = (s: string) => {
    const bytes = text.encode(s);
    data.set(bytes, manifest);
    manifest += bytes.length;
  };
  string('!PlayAsManifest0\0');
  data[manifest++] = parts.length;
  parts.forEach(([name, x, width], i) => {
    const list = 0x5800 + i * 0x60;
    const vertices = list + 0x20;
    words.setUint32(list, 0x01003006);
    words.setUint32(list + 4, segment + vertices);
    words.setUint32(list + 8, 0x05000204);
    words.setUint32(list + 16, 0xdf000000);
    words.setInt16(vertices, x);
    words.setInt16(vertices + 16, x + width);
    words.setInt16(vertices + 32, x);
    words.setInt16(vertices + 34, 1);
    string(name + '\0');
    words.setUint32(manifest, list);
    manifest += 4;
  });
  return data;
}

function firstVertexX(data: Uint8Array, root: number) {
  const words = view(data);
  let list = offset(root);
  while (data[list] === 0xde) list = offset(words.getUint32(list + 4));
  expect(data[list]).toBe(1);
  return words.getInt16(offset(words.getUint32(list + 4)));
}

describe('OoT equipment import', () => {
  it('converts a child Hylian Shield only when moving it out of its authored back pose', async () => {
    const model = playAs([['Shield.2', 1870, 100], ['Blade.1', 0, 500]]);
    const shield = (await resolveEquipmentInput(model, 'child.zobj')).find(i => i.targetId === 'oot:shield:hylian')!;
    const prepared = new Uint8Array(0x5800);
    prepared.set(new TextEncoder().encode('HEYLOOKHERE'), 0x5000);
    const child = applyEquipmentOverridesToPreparedOotModel(prepared, 'child', [shield]).data;
    expect(firstVertexX(child, OOT_LINK_CHILD_OFFSETS.LUT_DL_SHIELD_HYLIAN_BACK)).toBe(1870);

    const adult = applyEquipmentOverridesToPreparedOotModel(prepared, 'adult', [shield]).data;
    const list = offset(view(adult).getUint32(offset(OOT_LINK_ADULT_OFFSETS.LUT_DL_SHIELD_HYLIAN) + 4));
    expect(adult[list]).toBe(0xda);
    const matrix = offset(view(adult).getUint32(list + 4));
    const fixed = (i: number) => view(adult).getInt16(matrix + i * 2) + view(adult).getUint16(matrix + 32 + i * 2) / 65536;
    /* Matching rim tip in the stock adult hand and child back lists. */
    const x = 1870 * fixed(0) + 602 * fixed(4) - 227 * fixed(8) + fixed(12);
    expect(Math.abs(x - (-1612))).toBeLessThan(2);
  });

  it.each([[2, 600], [60, -300]])('selects the sheathed mesh for a hilt %i units wide', async (width, expected) => {
    const model = playAs([['Hilt.1', -300, width], ['Sheath', -700, 2], ['Blade.1', 600, 500]]);
    const [sword] = await resolveEquipmentInput(model, 'child.zobj');
    const root = 0x0a000010;
    const result = directEquipmentObject('oot', 'eq_kokiri_sword', [root], new Uint8Array(0x20), new Map([[sword.targetId, sword]]))!;
    expect(result.hasSheath).toBe(true);
    /* The final two lists place the sheathed weapon on the child/adult back. */
    for (const tail of [0x40, 0x20]) {
      const mesh = view(result.data).getUint32(result.data.length - tail + 12);
      expect(firstVertexX(result.data, mesh)).toBe(expected);
    }
    if (width === 2) expect(firstVertexX(result.data, root)).toBe(600);
  });
});
