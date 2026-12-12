# Decotron

Mod de [Geode](https://geode-sdk.org) para Geometry Dash 2.2091 que decora niveles.

Decora tu nivel desde el editor. Pulsa el botón **IA**.

- **Modo IA**: escribe cómo lo quieres (p. ej. *cueva de cristales azules*).
- **Solo zona**: marca las esquinas **A** y **B** (centro de la pantalla) o selecciona objetos.
- **Todo el nivel**: decora todo y cambia también fondo, suelo y línea.
- **Copiar deco**: selecciona un trozo ya decorado (bloques y deco) y guárdalo.
  - **Calcar**: pone la misma deco sobre bloques con la misma forma.
  - **Mosaico**: repite la deco tal cual a lo largo de la zona.
- **Deshacer**: borra la última generación (los colores cambiados no vuelven).

La deco se crea como *no touch*, así que no cambia el gameplay.
El modo IA necesita la **clave** en los ajustes del mod. Calcar y Mosaico funcionan sin internet.

## Instalar

1. En GitHub: pestaña **Actions** → la última ejecución en verde → descarga **Decotron**.
2. Descomprime y copia el `.geode` a la carpeta `geode/mods` del juego.
3. En los ajustes del mod pega tu clave.

## Servidor

`worker/` es un Cloudflare Worker que usa Workers AI. La clave es el secreto `DECOTRON_KEY`
(para cambiarla: `cd worker && npx wrangler secret put DECOTRON_KEY`).
