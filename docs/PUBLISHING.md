# Publish a Dessendre world

Dessendre builds a static release tree. It needs HTTP(S), not an application server or a site generator.

## Static hosting

From the Dessendre checkout:

```sh
WORLD=/absolute/path/to/my-world
python3 -m pip install -r tools/requirements.txt
./tools/build.sh "$WORLD"
./tools/export.sh "$WORLD" /absolute/path/to/staging/world
python3 -m http.server 8099 --directory /absolute/path/to/staging
```

Open `http://localhost:8099/world/`. Publish the staging tree as a release, not one file at a time. The host must serve `/world/` as an index, or redirect there from `/world`. Use HTTPS in production; WebGPU and optional browser-local speech are not available on an insecure origin. WebGL2 still runs the world without that model.

Serve `.wasm` as `application/wasm`. Keep HTML revalidatable and include the `v` query in cache keys for release files, or revalidate those files. When rolling back, restore the whole release. A world can load with no network beyond these files; the page may request fonts and optional browser-local voice downloads its model separately.

## Text entrances

Keep canonical text links and a short description in the world’s HTML so they work without JavaScript or WebGL.
Export into a static generator’s output if the world is a subdirectory, or build the text pages next to the
world’s entry if the world owns the origin root. [The Atelier’s publishing guide](https://github.com/JustinWoodring/atelier/blob/main/docs/ENGINEERING.md#package-and-publish)
shows the second approach: the portfolio generates its own text pages and ships them with the Dessendre bundle.

## Rebuild from CI

Check out the world and engine into separate directories and pin the engine revision. Install Emscripten, Python 3.11+ and `tools/requirements.txt`, plus world-specific asset tools. A text-only update can reuse the committed light bake. Re-bake when geometry, furniture, or the light rig changes.

Upload a preview artifact before enabling deployment. At its final subpath, verify the entry card and text navigation, a journal added in the current site revision, and any world-local interactions. Check that the deploy step promotes the entire build only after these checks, and scope checkout credentials to read access. Never put deploy credentials or private content in `world.yaml`, `content/`, or `assets/`: the browser receives the whole bundle.

## The Parlour on GitHub Pages

In the Dessendre repository, set **Settings → Pages → Build and deployment → Source** to **GitHub Actions**. If the `github-pages` environment has deployment branch restrictions, allow `main`.

CI exports the audited Parlour into `_site/` and uploads it as the downloadable `parlour-site` preview. A successful `main` push (or a manual run on `main`) also packages that same tree for Pages and deploys it. Pull requests build the preview but never deploy.

Pages publishes the contents of `_site/` at [justinwoodring.github.io/dessendre/](https://justinwoodring.github.io/dessendre/), not under an `_site/` URL. Use relative links for world files so they resolve under the `/dessendre/` project subpath. To preview that layout locally, extract the artifact into a `dessendre/` directory and serve its parent.

