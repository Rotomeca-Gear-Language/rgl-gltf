#!/bin/bash
# Télécharge les modèles d'exemple de Khronos utilisés par les tests, à une révision figée, et vérifie leur empreinte.
# Ils ne sont pas dans le dépôt (licences propres à chaque modèle, 4 Mo pour la lampe) : voir tests/samples/khronos/.
set -euo pipefail
cd "$(dirname "$0")/samples/khronos"
REV=6927e3f720516e33929f0361d564a2c075f4b3d2
BASE=https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/$REV/Models
while read -r _ file; do
  case "$file" in
    SimpleSkin*) path=SimpleSkin/glTF ;;
    MorphPrimitivesTest*) path=MorphPrimitivesTest/glTF ;;
    Cameras*) path=Cameras/glTF ;;
    TextureTransformTest*) path=TextureTransformTest/glTF ;;
    LightsPunctualLamp*) path=LightsPunctualLamp/glTF-Binary ;;
    *) echo "modèle inconnu : $file" >&2; exit 1 ;;
  esac
  [ -f "$file" ] || curl -fsSL --retry 3 -o "$file" "$BASE/$path/$file"
done < ../../khronos.sha256
sha256sum --quiet -c ../../khronos.sha256
echo "Modèles Khronos : ok"
