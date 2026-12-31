#!/bin/bash
# ablation trees on the Windows PC: ABLM = the pack-built tree with the 6 scenery model archives (aar.model) taken from the owner's ARM Data;
# ABLA = ABLM + the 93 car archives (aar.section), BG / BG0 / BG1 / BGTexture, Effect / Rain and DiaThumb.atx from the ARM Data (all rebuilt archives = ARM's; what remains different is cddata / sound)
set -eu
source /code/pc_assets/aar_work/val/winenv.sh
ARM=/code/dgtyp3zzzz.tar/Data
R="C:\\Users\\<user>\\densha\\fvtrees"
O=(-i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes)
$WIN_H cmd "robocopy $R\\PACK\\Data $R\\ABLM\\Data /E /NFL /NDL /NJH /NJS /NP /MT:2" > /dev/null || true
for f in ChuoModel JoinModel OsakaModel TokaidoModel YamanoteAModel YamanoteBModel; do
  scp -q "${O[@]}" $ARM/$f.aar "$WIN_HOST:C:/Users/<user>/densha/fvtrees/ABLM/Data/$f.aar"
done
echo "ABLM models: $($WIN_H cmd "dir $R\\ABLM\\Data\\*Model.aar /b" | tr -d '\r' | wc -l) files"
$WIN_H cmd "robocopy $R\\ABLM\\Data $R\\ABLA\\Data /E /NFL /NDL /NJH /NJS /NP /MT:2" > /dev/null || true
cd $ARM
for f in $(ls *.aar | grep -v -E "TextureD|TextureN|TexD|TexN|Model.aar|JoinTexture|OsakaTextureD"); do
  scp -q "${O[@]}" $ARM/$f "$WIN_HOST:C:/Users/<user>/densha/fvtrees/ABLA/Data/$f"
done
scp -q "${O[@]}" $ARM/DiaThumb.atx "$WIN_HOST:C:/Users/<user>/densha/fvtrees/ABLA/Data/DiaThumb.atx"
echo "ABL done: $(ls *.aar | grep -v -E 'TextureD|TextureN|TexD|TexN|Model.aar|JoinTexture' | wc -l) archives copied to ABLA"
