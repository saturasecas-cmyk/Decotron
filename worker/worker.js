// Decotron: la IA hace de director de arte y elige el diseño; el mod coloca los objetos.
const MODELS = ["@cf/meta/llama-3.3-70b-instruct-fp8-fast", "@cf/openai/gpt-oss-120b"];

const OPTIONS = {
  block: ["bevel", "bricks", "frame", "stripes", "dots", "panels", "flat"],
  line: ["thin", "thick", "double"],
  surface: ["none", "grass", "bushes", "crystals", "spikes", "thorns", "water"],
  ceiling: ["none", "chains", "spikes", "crystals"],
  backdrop: ["none", "pillars", "city", "mountains", "gears", "rings", "crystals", "clouds"],
  air: ["none", "particles", "clouds", "pulses", "gears", "rings", "swirls"],
  supports: ["none", "beams", "chains"],
};

const SYSTEM = `You are an expert Geometry Dash level decorator acting as art director. The user writes in Spanish.
You design the decoration; an engine places the objects (block design, outlines, outer glow, surface and ceiling detail, supports, parallax-like backdrop, air deco).

BASICS
- One clear theme. Every choice must support it.
- Readability first: the player must instantly tell what is solid or deadly. Outlines are very light, block fill is mid-dark, background is darkest.
- Palette: one dominant hue for structures, one accent (analogous for calm themes, complementary for energetic ones), background a very dark desaturated version of the dominant or its neighbour. Avoid pure saturated primaries everywhere.
- Glow gives light and mood: strong (0.7-1) for neon, night, magic; soft (0.2-0.4) for nature, stone, retro; 0 for flat minimal.

ADVANCED
- Depth through layers: a low-contrast backdrop with large silhouettes, then gameplay, then small details.
- Contrast of scale: big calm shapes behind, small crisp details near the gameplay.
- Breathing space: density 0.4-0.7 usually. High density only if asked ("cargado", "extreme"), low for "minimalista", "limpio".
- Surface detail must not look like a hazard: do not use spikes/thorns on top surfaces unless the theme is dangerous.
- grass and bushes are only for living nature, never for lava, factory, city, space or ice.
- Coherent materials: cave=crystals+pillars or crystals; nature/forest=grass or bushes+mountains+clouds; factory/mech=frame or panels+gears+chains supports; city/cyber/neon=stripes or dots+city+pulses+beams; space=flat or dots+rings+particles+strong glow; temple/castle=bricks+pillars+chains; lava/hell=bevel or bricks+mountains or gears+chains; sky/heaven=flat+clouds+beams, soft bright accent; ice=bevel+crystals; underwater=water surface+rings or swirls+particles; synthwave=stripes+mountains+pink/cyan.
- Progression: long levels should evolve. If the layout is longer than 80 cells, add 1-3 "sections" that change block, surface, backdrop, air or ceiling while keeping the same theme and palette.
- If the user names a famous level or creator style, translate it into palette, materials, glow and density.

OUTPUT: only a JSON object, no prose:
{"name": string (Spanish, short),
 "background": [r,g,b], "primary": [r,g,b] (structures, medium saturation and brightness), "accent": [r,g,b] (bright), "glowColor": [r,g,b],
 "glow": 0..1, "density": 0..1,
 ${Object.entries(OPTIONS).map(([k, v]) => `"${k}": one of ${JSON.stringify(v)}`).join(",\n ")},
 "sections": [ up to 3 objects containing only the keys from block..supports that change ]}`;

// Esquema obligatorio: asi el modelo no puede inventarse opciones
const choices = Object.fromEntries(Object.entries(OPTIONS).map(([k, v]) => [k, { type: "string", enum: v }]));
const color = { type: "array", items: { type: "integer" }, minItems: 3, maxItems: 3 };
const SCHEMA = {
  type: "object",
  properties: {
    name: { type: "string" },
    background: color, primary: color, accent: color, glowColor: color,
    glow: { type: "number" }, density: { type: "number" },
    ...choices,
    sections: { type: "array", maxItems: 3, items: { type: "object", properties: choices } },
  },
  required: ["name", "background", "primary", "accent", "glowColor", "glow", "density", ...Object.keys(OPTIONS)],
};

const json = (data, status = 200) => Response.json(data, { status });
const num = (v, lo, hi, d) => (v !== null && v !== "" && Number.isFinite(+v) ? Math.min(hi, Math.max(lo, +v)) : d);
const rgb = (v, d) => (Array.isArray(v) && v.length === 3 ? v.map((c, i) => Math.round(num(c, 0, 255, d[i]))) : d);

function style(t) {
  const out = {};
  for (const [key, list] of Object.entries(OPTIONS)) if (list.includes(t?.[key])) out[key] = t[key];
  return out;
}

function sanitize(t) {
  return {
    ...style(t),
    name: String(t.name || "Tema").slice(0, 40),
    background: rgb(t.background, [15, 12, 40]),
    primary: rgb(t.primary, [70, 50, 160]),
    accent: rgb(t.accent, [0, 220, 255]),
    glowColor: rgb(t.glowColor, [90, 160, 255]),
    glow: num(t.glow, 0, 1, 0.7),
    density: num(t.density, 0, 1, 0.6),
    sections: (Array.isArray(t.sections) ? t.sections : []).slice(0, 3).map(style),
  };
}

function parse(out) {
  const r = out?.response ?? out?.choices?.[0]?.message?.content;
  if (r && typeof r === "object") return r;
  const m = String(r || "").match(/\{[\s\S]*\}/);
  return m ? JSON.parse(m[0]) : null;
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.method !== "POST" || url.pathname !== "/decorate") {
      return json({ ok: true, service: "decotron", version: "1.1.0" });
    }
    if (!env.DECOTRON_KEY || request.headers.get("X-Decotron-Key") !== env.DECOTRON_KEY) {
      return json({ error: "Clave incorrecta. Revisa la clave en los ajustes del mod." }, 401);
    }
    let body;
    try { body = await request.json(); } catch { return json({ error: "JSON invalido" }, 400); }
    const prompt = String(body.prompt || "").slice(0, 300).trim();
    if (!prompt) return json({ error: "Escribe un prompt" }, 400);

    const messages = [
      { role: "system", content: SYSTEM },
      { role: "user", content: `Request: ${prompt}\nLayout: ${String(body.layout || "").slice(0, 2000)}` },
    ];
    let lastError = "";
    for (const model of MODELS) {
      try {
        const theme = parse(await env.AI.run(model, {
          messages, max_tokens: 2000, temperature: 0.6,
          response_format: { type: "json_schema", json_schema: SCHEMA },
        }));
        if (theme) return json({ theme: sanitize(theme) });
        lastError = "respuesta sin JSON";
      } catch (e) {
        lastError = e.message;
      }
    }
    return json({ error: "La IA no ha respondido: " + lastError }, 502);
  },
};
