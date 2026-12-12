// Decotron: convierte un prompt en un "tema" de decoración que el mod aplica al nivel.
const MODELS = ["@cf/meta/llama-3.3-70b-instruct-fp8-fast", "@cf/meta/llama-4-scout-17b-16e-instruct"];

const OUTLINE = ["none", "lines"];
const FILL = ["none", "black", "brick", "chipped", "pattern", "glass", "mech", "cracked", "wood", "squares"];
const TOP = ["none", "grass", "crystal", "rock", "wavy"];
const AIR = ["none", "clouds", "pulses", "crystals", "rocks", "arrows"];

const SYSTEM = `You are a Geometry Dash level decoration art director.
Given the user's request (often in Spanish) and a summary of the level layout, answer ONLY with a JSON object:
{"name": string,
 "background": [r,g,b], "ground": [r,g,b], "line": [r,g,b],
 "primary": [r,g,b], "secondary": [r,g,b], "glow": [r,g,b], "air": [r,g,b],
 "outline": ${JSON.stringify(OUTLINE)},
 "fill": ${JSON.stringify(FILL)},
 "top": ${JSON.stringify(TOP)},
 "glowStrength": 0..1,
 "airType": ${JSON.stringify(AIR)},
 "airDensity": 0..1,
 "airScale": 0.4..2,
 "pillars": true|false}
For the list-valued fields choose exactly one string from the list. primary colors the block fill, secondary the pieces on top of surfaces and the pillars.
Keep the background dark enough for gameplay to stay readable and make the palette coherent with the request.`;

const json = (data, status = 200) => Response.json(data, { status });
const num = (v, lo, hi, d) => (Number.isFinite(+v) ? Math.min(hi, Math.max(lo, +v)) : d);
const pick = (v, list, d) => (list.includes(v) ? v : d);
const rgb = (v, d) => (Array.isArray(v) && v.length === 3 ? v.map((c, i) => Math.round(num(c, 0, 255, d[i]))) : d);

function sanitize(t) {
  return {
    name: String(t.name || "Tema").slice(0, 40),
    background: rgb(t.background, [20, 20, 40]),
    ground: rgb(t.ground, [10, 10, 30]),
    line: rgb(t.line, [255, 255, 255]),
    primary: rgb(t.primary, [60, 60, 120]),
    secondary: rgb(t.secondary, [120, 120, 220]),
    glow: rgb(t.glow, [0, 200, 255]),
    air: rgb(t.air, [150, 150, 255]),
    outline: pick(t.outline, OUTLINE, "lines"),
    fill: pick(t.fill, FILL, "none"),
    top: pick(t.top, TOP, "none"),
    glowStrength: num(t.glowStrength, 0, 1, 0.6),
    airType: pick(t.airType, AIR, "none"),
    airDensity: num(t.airDensity, 0, 1, 0.3),
    airScale: num(t.airScale, 0.4, 2, 1),
    pillars: t.pillars === true,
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
      return json({ ok: true, service: "decotron" });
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
        const theme = parse(await env.AI.run(model, { messages, max_tokens: 600, temperature: 0.6 }));
        if (theme) return json({ theme: sanitize(theme) });
        lastError = "respuesta sin JSON";
      } catch (e) {
        lastError = e.message;
      }
    }
    return json({ error: "La IA no ha respondido: " + lastError }, 502);
  },
};
