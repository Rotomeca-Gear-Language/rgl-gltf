# glTF pour RGL

[![tests](https://github.com/Rotomeca-Gear-Language/rgl-gltf/actions/workflows/ci.yml/badge.svg)](https://github.com/Rotomeca-Gear-Language/rgl-gltf/actions/workflows/ci.yml)
[![docs](https://github.com/Rotomeca-Gear-Language/rgl-gltf/actions/workflows/docs.yml/badge.svg)](https://rotomeca-gear-language.github.io/rgl-gltf/)
[![version](https://img.shields.io/github/v/tag/Rotomeca-Gear-Language/rgl-gltf?label=version)](https://github.com/Rotomeca-Gear-Language/rgl-gltf/tags)
[![licence MIT](https://img.shields.io/github/license/Rotomeca-Gear-Language/rgl-gltf)](LICENSE)
[![glTF 2.0](https://img.shields.io/badge/glTF-2.0-blue)](https://www.khronos.org/gltf/)
[![cgltf 1.15](https://img.shields.io/badge/cgltf-1.15-blue)](https://github.com/jkuhlmann/cgltf)
[![meshoptimizer 1.3](https://img.shields.io/badge/meshoptimizer-1.3-blue)](https://github.com/zeux/meshoptimizer)
[![testé sous Linux](https://img.shields.io/badge/testé-Linux-lightgrey)](#essais)

Lire du glTF 2.0 (`.gltf`, `.glb`) avec [cgltf](https://github.com/jkuhlmann/cgltf) et optimiser les maillages avec [meshoptimizer](https://github.com/zeux/meshoptimizer).

Versions embarquées : cgltf 1.15 (`cgltf.h`, SHA-256 `efb169de…d9e9`) et meshoptimizer 1.3 (tag `v1.3`, archive SHA-256 `ca4f47d4…a145`). Licences MIT dans `third_party/`.

## Pourquoi un seul paquet pour deux bibliothèques
Une liaison `forge: native` ne passe ni pointeurs ni tableaux : la couche C (`shim/`) garde les données de son côté et RGL n'en voit que des numéros. Deux paquets séparés ne pourraient pas partager ces tampons, or la décompression `EXT_meshopt_compression` doit lire les tampons de cgltf. Les deux bibliothèques sont donc liées ensemble.

## Installer
Le paquet contient du C et du C++ à compiler : le projet doit l'autoriser dans son `rgl.json` (`package-trust.cpp`).

## Utiliser
```
import package Gltf as Gltf;

var doc: Gltf.load("perso.glb");
var positions: Gltf.attribute(doc, 0, 0, Gltf.POSITION, 0);   // tampon de flottants, 3 par sommet
var indices: Gltf.indices(doc, 0, 0);
var lod: Gltf.simplify(indices, positions, 600, 0.02);
```

## Ce qui est couvert
- Chargement, validation, décompression `EXT_meshopt_compression` (attributs, triangles, indices ; filtres octaédrique, quaternion, exponentiel).
- Maillages : positions, normales, tangentes, coordonnées de texture, couleurs, joints, poids, indices.
- Matériaux : couleur de base, métal, rugosité, émissif, transparence, double face, `unlit`, textures par emplacement (base, ORM, normale, occlusion, émissif).
- Morphing : cibles (position, normale, tangente), poids par défaut du maillage ou du nœud, noms des cibles.
- Caméras (perspective, orthographique), lumières `KHR_lights_punctual`, scènes multiples, squelette racine, échantillonneurs, images `basisu` et `webp`.
- Matériaux, suite : échelle de normale, force d'occlusion, `KHR_texture_transform`, extensions `emissive_strength`, `ior`, `clearcoat`, `transmission`, `specular`, `sheen`, `volume`, `iridescence`, `anisotropy`, `dispersion`.
- Nœuds (hiérarchie, matrice, position/rotation/échelle), squelettes (os, matrices inverses), animations (canaux, instants, valeurs, interpolation).
- meshoptimizer : ordre des triangles pour le cache de sommets, simplification (niveaux de détail).

## Limites
- Pas lus : Draco, `KHR_materials_pbrSpecularGlossiness`, `KHR_materials_variants`, `EXT_mesh_gpu_instancing`, `diffuse_transmission`, attributs personnalisés, `extras`.
- Les bandes et éventails de triangles, bandes et boucles de lignes sont convertis en listes d'indices ; points et lignes sont rendus tels quels. `primitiveMode` rend le mode glTF (4 = triangles).
- Les images dans des URI `data:` ne sont pas lues. Les images enfermées dans un `.glb` se lisent avec `gltf_image_bytes` (C) ou `imageBytes` (RGL).
- Les nombres passent par appel : l'import d'un modèle coûte un appel par composante. Bien pour un import ou un cuisson de ressources ; à remplacer par une copie en bloc si cela pèse au chargement du jeu.
- Pas encore testé : la décompression meshopt, Windows, Android (les essais tournent sous Linux).

## Essais
`RGL="dotnet /chemin/rgl.dll" tests/run.sh` (ou `rgl` dans le PATH) lance la couche C puis le paquet côté RGL, sur des modèles d'exemple de Khronos (téléchargés à une révision figée, empreintes vérifiées) et deux fichiers synthétiques de `tests/samples/`. Le code de sortie dit quel contrôle a échoué. La CI (`.github/workflows/ci.yml`) fait de même à chaque envoi.

## Documentation
Les commentaires `///` de `Gltf.forge` donnent la référence de l'API : `rgl doc check docs.rgl --strict` puis `rgl doc build docs.rgl` (voir `.github/workflows/docs.yml`). Le site (`docs/index.html` et `api.json`) est publié sur GitHub Pages après chaque fusion sur `main` ; il faut activer Pages dans les réglages du dépôt, source « GitHub Actions ».
