# OffRoad Qt

**Préparez vos sorties VTT et enduro sur Linux, même hors connexion.** Ouvrez une trace GPX, modifiez un passage sur la carte, puis exportez le parcours pour OsmAnd ou imprimez un roadbook A4.

Le portage en **C++20, Qt 6 et OpenGL** permet un affichage plus rapide et plus fluide que le portage Java initial, en particulier lors du zoom et du déplacement de la carte. OpenGL réutilise le fond de carte en texture pendant que le processeur prépare les détails du nouveau cadrage. Le point sous la souris reste fixe pendant le zoom.

![Boucle VTT de 24,46 km autour de Foix, avec le sens de parcours, les étapes et le profil d’altitude](demonstration/qt/foix.png)

[Voir le zoom animé](demonstration/qt/zoom.mp4) · [Voir la modification d’une trace](demonstration/qt/glissement.mp4) · [Guide complet](qt/README.md) · [Essais sur les 13 départements d’Occitanie](demonstration/qt/validation.md)

## Compiler et lancer

Il faut un compilateur C++20, CMake 3.21 ou plus récent, Qt 6.4 ou plus récent, OpenGL, EGL et zlib. La fenêtre exige **OpenGL 3.2** au minimum. La lecture des cartes, le routage et la création des GPX et des PDF fonctionnent sans JVM.

Sur Kubuntu 26.04, installez les dépendances puis compilez depuis le dépôt.

```sh
sudo apt update
sudo apt install git build-essential cmake qt6-base-dev qt6-qpa-plugins \
    qt6-wayland qt6-translations-l10n libqt6svg6 libgl-dev libopengl-dev \
    libegl-dev zlib1g-dev
git clone https://github.com/alex31/OffRoadQt.git
cd OffRoadQt
make qt
./offroad-qt demonstration/qt/boucle-foix.gpx
```

Le dépôt contient les sources, les profils de routage et les parcours d’exemple. La première compilation ne télécharge rien. Pour ajouter OffRoad au menu KDE, exécutez `./offroad-qt --installer` depuis son emplacement définitif.

## Ajouter une carte

La boucle de Foix s’ouvre sans carte. Pour voir les chemins et recalculer la trace, ouvrez **Cartes** avec **Ctrl+G**, cochez **Ariège**, puis cliquez sur **Télécharger**. Le catalogue propose les 13 départements d’Occitanie et un fond mondial.

Vous pouvez aussi copier vos fichiers OsmAnd `.obf` dans `~/.OffRoad/maps/` puis cliquer sur **Actualiser**, ou choisir un autre dossier. Le fond mondial seul ne contient pas le réseau routable des cartes régionales.

## Éditer une trace

- **Tirer la ligne** — maintenez le bouton gauche sur la trace et déplacez la souris. L’aperçu vert suit le pointeur. Relâchez pour appliquer le dernier détour valide. **Échap** abandonne le geste, **Maj + glisser** déplace la carte.
- **Remplacer une portion** — avec **Ctrl+E**, placez deux bornes sur la carte ou le profil. Ajoutez les passages souhaités, puis lancez le calcul en VTT (**F6**) ou en enduro (**F7**). [Comparez les deux tracés](demonstration/qt/portion-vtt.png) avant de valider. Le reste du parcours est conservé.
- **Revenir en arrière** — **Ctrl+Z** et **Ctrl+Y** fonctionnent aussi après avoir quitté l’édition. Dans [Historique](demonstration/qt/historique.png) (**Ctrl+H**), retirez une retouche et ses dépendances en [gardant les modifications indépendantes](demonstration/qt/historique-apres.png). L’historique dure jusqu’à la fermeture du logiciel.
- **Exporter** — **Ctrl+S** enregistre une copie GPX et protège le fichier d’origine. **Ctrl+B** ouvre le roadbook pour l’annoter, l’imprimer ou [produire un PDF](demonstration/qt/vtt-ariege.pdf).

## Lire le terrain

Les chevrons indiquent le sens du parcours. La [légende](demonstration/qt/legende-pistes.png) explique les grades de piste, la [difficulté VTT](demonstration/qt/legende-vtt.png) et l’état du sol. Le profil affiche les altitudes minimale et maximale du parcours complet et se recalcule après chaque modification. Les pointillés indiquent des altitudes estimées à partir des cartes locales.

Dans **Options → Chemins autorisés**, choisissez les classes utilisables en général ou [à titre exceptionnel](demonstration/qt/chemins-autorises.png) lors d’un glissement. Les calculs ordinaires évitent les accès privés. Tirer la ligne peut faire passer le trajet sur une voie privée. Les [hachures rouges](demonstration/qt/acces-prive.png) signalent ces accès pour permettre de [les contourner](demonstration/qt/contournement.png). Vérifiez sur place les restrictions et les panneaux. Les exemples sont des essais sur carte.

## Utiliser le terminal et lancer les tests

Pour lire les caractéristiques d’un GPX et créer un PDF, aucune carte ni fenêtre graphique n’est nécessaire.

```sh
./offroad-qt --info demonstration/vtt-ariege.gpx
./offroad-qt --pdf roadbook.pdf demonstration/vtt-ariege.gpx
```

Avec la carte de l’Ariège, calculez un itinéraire VTT en demandant d’éviter les gués.

```sh
./offroad-qt -p vtt --sans-gues --gpx sortie.gpx 42.963,1.606 42.918,1.582
```

`make test-qt` lance les tests Qt hors écran et le contrôle des textures OpenGL. Les tests de terrain indiquent les cartes manquantes et ignorent les cas correspondants. `make paquet-qt` crée une archive Linux avec le binaire, les sources et des exemples, sans vos cartes ni vos préférences.

Le projet accepte aussi une construction CMake depuis la racine.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/qt/offroad-qt
```

## Licence et origine

OffRoad Qt est un portage indépendant pour Linux du projet communautaire [OffRoad](https://sourceforge.net/projects/offroadosm/). Le code est distribué sous [GNU GPL version 3 ou ultérieure](LICENSE). Les [profils de routage](resources/routing/routing.xml) proviennent d’[OsmAnd-resources](https://github.com/osmandapp/OsmAnd-resources/tree/1e2d2069fca91186238640fccea403053d1c4d40) et sont accompagnés de [leur licence](resources/LICENSE). Voir aussi les [sources de référence](qt/README.md#provenance).

Cartographie et données des démonstrations © [les contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright).
