// Export the Photoshop frame animation without baking a 4K image for every frame.
// Run from the project root. Only the artist's export step needs ag-psd and pngjs.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { readPsd, initializeCanvas } = require('ag-psd');
const { PNG } = require('pngjs');

const input = process.argv[2] || 'assets/menu_background.psd';
const output = process.argv[3] || 'assets/menu_animation';
const pixels = (width, height) => ({ width, height, data: Buffer.alloc(width * height * 4) });
initializeCanvas(() => { throw Error('Expected raster layers'); }, pixels);
const psd = readPsd(fs.readFileSync(input), { useImageData: true, skipCompositeImageData: true, skipThumbnail: true });
const animation = psd.imageResources?.animations;
assert(animation?.animations[0]?.frames.length && animation.frames.length, 'Save the PSD with a frame animation');
const sequence = animation.animations[0].frames;
// Photoshop stores whole centiseconds. At 12 fps the nearest exposure times
// give an 8/9/8 pattern. Preserve the exact average rate for the game.
const delays = new Map(animation.frames.map(f => [f.id, Math.round(f.delay * 100)]));
const durations = sequence.map(id => delays.get(id));
assert(durations.every(d => d > 0), 'Each frame needs a positive delay');
const total = durations.reduce((sum, d) => sum + d, 0);
let elapsed = 0;
durations.forEach((delay, i) => {
    elapsed += delay;
    assert(Math.abs(elapsed - (i + 1) * total / sequence.length) <= 0.5,
        'Use a constant frame rate, rounded to the nearest centisecond');
});

// The original PNG stays the fallback. Replace only the rectangles that contain
// baked fire, light and fog with the underlying painting before drawing the cels.
function original(name) {
    const layer = psd.children.find(l => l.name === name);
    assert(layer?.imageData, 'Missing original PSD layer ' + name);
    return layer;
}

const painting = original('main');
const arch = original('Layer 15');
assert(painting.left === 0 && painting.top === 0 && painting.right === psd.width && painting.bottom === psd.height,
    'The main painting must cover the entire canvas');

function underlay(names) {
    const items = names.map(original);
    const left = Math.min(...items.map(l => l.left));
    const top = Math.min(...items.map(l => l.top));
    const width = Math.max(...items.map(l => l.right)) - left;
    const height = Math.max(...items.map(l => l.bottom)) - top;
    const imageData = pixels(width, height);
    const { data } = imageData;
    // Cover the baked brushwork with a one-pixel margin for filtering. Leave
    // untouched canvas (including any partially transparent pixels) in the PNG.
    for (const layer of items) {
        const src = layer.imageData;
        for (let y = 0; y < src.height; ++y) {
            for (let x = 0; x < src.width; ++x) {
                if (!src.data[(y * src.width + x) * 4 + 3]) continue;
                const u = x + layer.left - left, v = y + layer.top - top;
                for (let j = Math.max(0, v - 1); j <= Math.min(height - 1, v + 1); ++j) {
                    for (let i = Math.max(0, u - 1); i <= Math.min(width - 1, u + 1); ++i) data[(j * width + i) * 4 + 3] = 255;
                }
            }
        }
    }
    for (let y = top; y < top + height; ++y) {
        for (let x = left; x < left + width; ++x) {
            const d = ((y - top) * width + x - left) * 4;
            if (!data[d + 3]) continue;
            const base = (y * psd.width + x) * 4;
            const s = ((y - arch.top) * arch.imageData.width + x - arch.left) * 4;
            const inArch = x >= arch.left && x < arch.right && y >= arch.top && y < arch.bottom;
            const a = inArch ? arch.imageData.data[s + 3] * (arch.opacity ?? 1) / 255 : 0;
            for (let c = 0; c < 3; ++c) {
                const color = painting.imageData.data[base + c];
                data[d + c] = a ? Math.round(color * (1 - a) + arch.imageData.data[s + c] * a) : color;
            }
        }
    }
    return { left, top, imageData };
}

function flatten(layers) {
    return layers.flatMap(layer => {
        if (layer.hidden && !layer.animationFrames?.some(f => f.enable)) return [];
        if (layer.children) return flatten(layer.children);
        if (layer === painting || layer === arch) return [];
        assert(layer.imageData && layer.blendMode === 'normal', 'Expected a normal raster layer at ' + layer.name);
        return [layer];
    });
}

const layers = [
    underlay(['Layer 19', 'Layer 16', 'Layer 18', 'Layer 17']),
    underlay(['Layer 8']),
    ...flatten(psd.children),
];

// Pack tall images first, trying a few shelf widths. Transparent gutters keep
// bilinear sampling from picking up paint belonging to an adjacent cel.
const gutter = 2;
const ordered = layers.map(({ imageData: { width, height } }, id) => ({ id, width, height }))
    .sort((a, b) => b.height - a.height || b.width - a.width);
function pack(width) {
    const shelves = [], rects = [];
    let height = 0;
    for (const sprite of ordered) {
        const w = sprite.width + 2 * gutter, h = sprite.height + 2 * gutter;
        if (w > width) return;
        let row, bestFit = Infinity;
        for (const shelf of shelves) {
            const gap = Math.min(shelf.w - w, shelf.h - h);
            if (gap >= 0 && gap < bestFit) {
                row = shelf;
                bestFit = gap;
            }
        }
        if (!row) {
            if (height + h > 4096) return;
            row = { x: 0, y: height, w: width, h };
            shelves.push(row);
            height += h;
        }
        rects[sprite.id] = [row.x + gutter, row.y + gutter, sprite.width, sprite.height];
        // Smaller cels, especially embers, can use the space beneath this one.
        if (row.h > h) shelves.push({ x: row.x, y: row.y + h, w, h: row.h - h });
        row.x += w;
        row.w -= w;
    }
    return { width, height, rects };
}

let best;
for (let width = 2048; width <= 4096; width += 16) {
    const p = pack(width);
    if (p && p.height <= 4096 && (!best || p.width * p.height < best.width * best.height)) best = p;
}
assert(best, 'Menu layers must fit one 4096 x 4096 atlas');
const atlas = pixels(best.width, best.height);
const frames = sequence.map(() => []);
layers.forEach((layer, id) => {
    const [x, y, w, h] = best.rects[id];
    // Bake premultiplied colors so that linear filtering preserves dry-brush edges.
    const { data } = layer.imageData;
    for (let p = 0; p < data.length; p += 4) {
        const a = data[p + 3] / 255;
        if (a === 1) continue;
        for (let c = 0; c < 3; ++c) data[p + c] = Math.round(data[p + c] * a);
    }
    for (let row = 0; row < h; ++row) {
        atlas.data.set(data.subarray(row * w * 4, (row + 1) * w * 4), ((y + row) * atlas.width + x) * 4);
    }
    // Photoshop stores visibility, offsets and opacity for groups of frame IDs.
    const states = new Map();
    for (const state of layer.animationFrames || []) {
        for (const frame of state.frames) states.set(frame, state);
    }
    sequence.forEach((frame, i) => {
        const state = states.get(frame) || {};
        if (!(state.enable ?? !layer.hidden)) return;
        const alpha = Math.round(255 * (state.opacity ?? layer.opacity ?? 1));
        const offset = state.offset || { x: 0, y: 0 };
        if (alpha) frames[i].push([id, layer.left + offset.x, layer.top + offset.y, alpha]);
    });
});

const manifest = {
    canvas: [psd.width, psd.height],
    frameMs: total * 10 / sequence.length,
    rects: best.rects,
    frames,
};
fs.mkdirSync(output, { recursive: true });
fs.writeFileSync(path.join(output, 'atlas.png'), PNG.sync.write(atlas));
fs.writeFileSync(path.join(output, 'frames.json'), JSON.stringify(manifest) + '\n');
console.log(`${frames.length} frames at ${1000 / manifest.frameMs} fps, ${layers.length} layers, ${atlas.width} x ${atlas.height} atlas`);
