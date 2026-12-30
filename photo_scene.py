"""Open a read-only view of the local EPSG:32648 mesh at E N (metres)."""

import argparse
import json
import os
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from time import monotonic

ROOT = Path(os.environ.get('GIS_SCENE_ROOT') or Path(__file__).resolve().parent)
MODULES = (
    'build/three.module.js', 'build/three.core.js',
    'examples/jsm/controls/OrbitControls.js',
    'examples/jsm/loaders/GLTFLoader.js',
    'examples/jsm/utils/BufferGeometryUtils.js',
)

PAGE = '''<!doctype html><meta charset="utf-8"><title>实景三维</title>
<link rel="icon" href="data:,">
<style>
body{margin:0;background:#20303e;color:white;font:15px system-ui}
canvas{display:block}output{position:fixed;top:12px;left:12px;background:#102030dc;padding:10px;border-radius:6px;pointer-events:none}
</style>
<output>正在加载本地模型…</output>
<script type="importmap">{"imports":{"three":"/vendor/build/three.module.js"}}</script>
<script type="module">
import * as THREE from 'three';
import {OrbitControls} from '/vendor/examples/jsm/controls/OrbitControls.js';
import {GLTFLoader} from '/vendor/examples/jsm/loaders/GLTFLoader.js';
const [east,north,x,z,top,urls] = __DATA__;
const info = document.querySelector('output');
try {
    const scene = new THREE.Scene();
    const loader = new GLTFLoader();
    const models = await Promise.all(urls.map(url => loader.loadAsync(url)));
    for (const model of models) scene.add(model.scene);
    scene.updateMatrixWorld(true);
    const ray = new THREE.Raycaster(new THREE.Vector3(x,top+1,z), new THREE.Vector3(0,-1,0));
    const hit = ray.intersectObjects(scene.children,true)[0];
    if (!hit) throw Error('该坐标未命中模型表面');
    const renderer = new THREE.WebGLRenderer({antialias:true});
    renderer.setClearColor(0x20303e);
    document.body.append(renderer.domElement);
    scene.add(new THREE.HemisphereLight(0xffffff,0xcccccc,2.5));
    const marker = new THREE.Mesh(new THREE.SphereGeometry(0.35),
        new THREE.MeshBasicMaterial({color:0xff3924,depthTest:false}));
    marker.position.copy(hit.point);
    marker.renderOrder = 1;
    scene.add(marker);
    const camera = new THREE.PerspectiveCamera(45,1,0.1,1500);
    camera.position.copy(hit.point).add(new THREE.Vector3(0,30,20));
    const controls = new OrbitControls(camera,renderer.domElement);
    controls.target.copy(hit.point);
    controls.update();
    const draw = () => renderer.render(scene,camera);
    function resize() {
        renderer.setSize(innerWidth,innerHeight);
        camera.aspect = innerWidth/innerHeight;
        camera.updateProjectionMatrix();
        draw();
    }
    controls.addEventListener('change',draw);
    window.addEventListener('resize',resize);
    resize();
    info.textContent = `EPSG:32648   E ${east}   N ${north}　左键旋转 · 右键平移 · 滚轮缩放`;
} catch (error) {
    info.textContent = error.message;
} finally {
    fetch('/done');
}
</script>'''


def view(east, north):
    cache = ROOT / 'model_cache'
    manifest = json.loads((cache / 'manifest.json').read_text(encoding='utf-8'))
    if manifest['crs'] != 'EPSG:32648':
        raise ValueError('模型坐标系不是 EPSG:32648')
    e0, n0, _ = manifest['origin']
    x, y = east - e0, north - n0
    files = {'/vendor/' + name: ROOT / 'static/vendor' / name for name in MODULES}
    urls = []
    heights = []
    for tile in manifest['tiles']:
        if not tile['detail']:
            continue
        (left, bottom, _), (right, top, high) = tile['bounds_local_enh']
        if left <= x <= right and bottom <= y <= top:
            heights.append(high)
        # Include neighbours visible across the edge of the target tile.
        if left-30 <= x <= right+30 and bottom-30 <= y <= top+30:
            url = tile['url']
            urls.append(url)
            files[url] = cache / Path(url).name
    if not heights:
        raise ValueError('坐标超出本地细节模型范围')
    data = [east, north, x, -y, max(heights), urls]
    return PAGE.replace('__DATA__', json.dumps(data)).encode(), files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('E', type=float)
    parser.add_argument('N', type=float)
    args = parser.parse_args()
    try:
        page, files = view(args.E, args.N)
    except (OSError, ValueError) as error:
        parser.error(str(error))

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == '/':
                body, mime = page, 'text/html; charset=utf-8'
            elif self.path == '/done':
                self.server.done = True
                body, mime = b'', 'text/plain'
            elif self.path in files:
                path = files[self.path]
                try:
                    body = path.read_bytes()
                except OSError:
                    self.send_error(404)
                    return
                mime = 'text/javascript' if path.suffix == '.js' else 'model/gltf-binary'
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header('Content-Type', mime)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

    with HTTPServer(('127.0.0.1', 0), Handler) as server:
        server.done = False
        server.timeout = 1
        os.startfile(f'http://127.0.0.1:{server.server_port}/')
        deadline = monotonic() + 90
        while not server.done and monotonic() < deadline:
            server.handle_request()


if __name__ == '__main__':
    main()
