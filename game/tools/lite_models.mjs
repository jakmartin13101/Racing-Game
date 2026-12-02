// Builds the Lite graphics preset's models, cut down to a Wii-sized budget:
// - public/models/truck_lite.glb from truck_lod.glb: about 14k triangles instead of 23k (the body keeps its shape,
//   so every truck stays easy to tell apart; the breakable parts keep their names for the damage code)
// - public/models/env/<name>/<name>_lite.glb next to each _lod.glb: a few hundred triangles a model, textures at
//   256 px (128 px for the detail maps)
//   npm i --no-save @gltf-transform/core @gltf-transform/extensions @gltf-transform/functions meshoptimizer sharp
//   node tools/lite_models.mjs [truck | name …]
import { readdirSync, existsSync, statSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { NodeIO } from '@gltf-transform/core';
import { simplify, simplifyPrimitive, weld, prune, dedup, textureCompress, compactPrimitive } from '@gltf-transform/functions';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { MeshoptSimplifier } from 'meshoptimizer';
import sharp from 'sharp';

const here = path.dirname(fileURLToPath(import.meta.url));
const ENV = path.join(here, '..', 'public', 'models', 'env');

// triangles per model. Cut-out foliage (leaf cards) keeps more, or the cards fall apart
const BUDGET = { default: 500, island_tree_01: 3000, shrub_01: 1200, shrub_02: 1200, shrub_03: 1200, shrub_04: 1200,
  dry_branches_medium_01: 1200, dead_tree_trunk: 800, dead_tree_trunk_02: 800, namaqualand_cliff_02: 900, street_lamp_01: 700,
  painted_wooden_bench: 400, wooden_picnic_table: 400 };

const io = new NodeIO().registerExtensions(ALL_EXTENSIONS);
await MeshoptSimplifier.ready;
const only = process.argv.slice(2);

// the truck: simplified mesh by mesh (the tyres and spares hold their tread longer, so they get a looser error);
// its materials are only names the game swaps for its own, so they are left alone (not deduplicated)
if (!only.length || only.includes('truck')) {
  const MODELS = path.join(here, '..', 'public', 'models');
  const doc = await io.read(path.join(MODELS, 'truck_lod.glb'));
  const SPEC = { body: [0.3, 0.004], glass: [0.3, 0.01], wheel: [0.5, 0.02], part_spare: [0.35, 0.03], part_lightbar: [0.4, 0.01] };
  await doc.transform(weld());
  for (const m of doc.getRoot().listMeshes()) {
    const key = Object.keys(SPEC).find((k) => m.getName().startsWith(k));
    if (key) for (const p of m.listPrimitives()) simplifyPrimitive(p, { simplifier: MeshoptSimplifier, ratio: SPEC[key][0], error: SPEC[key][1] });
  }
  await doc.transform(prune({ keepAttributes: true }));
  await io.write(path.join(MODELS, 'truck_lite.glb'), doc);
  console.log(`truck: ${(statSync(path.join(MODELS, 'truck_lite.glb')).size / 1024).toFixed(0)} KB`);
}

for (const name of readdirSync(ENV)) {
  const src = path.join(ENV, name, `${name}_lod.glb`);
  if (!existsSync(src) || (only.length && !only.includes(name))) continue;
  const doc = await io.read(src);
  const tris = () => doc.getRoot().listMeshes().flatMap((m) => m.listPrimitives())
    .reduce((s, p) => s + (p.getIndices() ? p.getIndices().getCount() : p.getAttribute('POSITION').getCount()) / 3, 0);
  const before = tris();
  const budget = BUDGET[name] ?? BUDGET.default;
  // simplify a little harder each pass until the model fits (meshoptimizer stops early on thin or open shapes)
  let ratio = Math.min(1, budget / before), error = 0.01;
  await doc.transform(weld());
  for (let pass = 0; pass < 6 && tris() > budget * 1.15; pass++) {
    await doc.transform(simplify({ simplifier: MeshoptSimplifier, ratio, error, lockBorder: false }));
    ratio = Math.min(1, ratio * budget / Math.max(1, tris()));
    error *= 2;
  }
  // still over (UV seams pin the edges of scanned rocks): collapse on position alone, for opaque materials only
  if (tris() > budget * 1.5) {
    for (const prim of doc.getRoot().listMeshes().flatMap((m) => m.listPrimitives())) {
      if (prim.getMaterial()?.getAlphaMode() !== 'OPAQUE' || !prim.getIndices()) continue;
      const idx = prim.getIndices(), pos = prim.getAttribute('POSITION');
      const share = idx.getCount() / 3 / tris();
      const target = Math.max(36, Math.floor(budget * share) * 3);
      const [out] = MeshoptSimplifier.simplifySloppy(new Uint32Array(idx.getArray()), new Float32Array(pos.getArray()), 3, null, target, 0.05);
      idx.setArray(pos.getCount() > 65535 ? out : new Uint16Array(out));
      compactPrimitive(prim);
    }
  }
  // colour textures at 256 px, normal and roughness/metal maps at 128 px (each keeps its format, so cut-outs keep alpha)
  const normals = new Set(doc.getRoot().listMaterials().flatMap((m) => [m.getNormalTexture(), m.getMetallicRoughnessTexture(), m.getOcclusionTexture()]).filter(Boolean));
  await doc.transform(
    textureCompress({ encoder: sharp, quality: 80, resize: [256, 256] }),
    dedup(), prune({ keepAttributes: true }),
  );
  for (const t of doc.getRoot().listTextures()) {
    if (!normals.has(t)) continue;
    t.setImage(await sharp(Buffer.from(t.getImage())).resize(128, 128, { fit: 'inside' }).toBuffer());
  }
  const out = path.join(ENV, name, `${name}_lite.glb`);
  await io.write(out, doc);
  console.log(`${name}: ${Math.round(before)} -> ${Math.round(tris())} triangles, ${(statSync(src).size / 1024).toFixed(0)} -> ${(statSync(out).size / 1024).toFixed(0)} KB`);
}
