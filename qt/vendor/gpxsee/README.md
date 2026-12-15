# Lecteur de cartes Garmin IMG

Ce répertoire contient une partie de [GPXSee](https://github.com/tumic0/GPXSee/tree/611ae37d035ee4815ad7563cd39642e187b189b6), de Martin Tůma et des contributeurs de GPXSee, révision `611ae37d035ee4815ad7563cd39642e187b189b6` du 13 décembre 2026.

L’amont indique la licence [GNU GPL version 3 uniquement](COPYING) dans [sa notice de licence](https://github.com/tumic0/GPXSee/blob/611ae37d035ee4815ad7563cd39642e187b189b6/README.md#license). L’implémentation R-tree de `common/rtree.h` conserve sa notice de domaine public. Les sources propres à OffRoad Qt restent sous leur licence d’origine. La version d’OffRoad Qt liée à ce lecteur est distribuée sous GPL version 3.

## Contenu et adaptations du 14 décembre 2026

Les chemins `common` et `map` reprennent une sélection des fichiers de `src` nécessaires à la lecture des données et des styles TYP. Le lecteur de cartes n’utilise ni l’interface de GPXSee ni son rendu cartographique. Il ne contient pas les cartes ni les collections d’icônes de GPXSee.

- Un fichier CMake construit une bibliothèque statique privée pour l’application.
- `imgdata.h` et `imgdata.cpp` ajoutent l’annulation de la lecture du répertoire et des dalles, limitent certaines tailles et acceptent uniquement les données directement lisibles.
- `trefile.cpp` ignore les dalles identifiées comme verrouillées.
- `style_img.cpp` conserve les styles topographiques et la lecture du TYP intégré. Les références aux symboles de l’application amont et aux styles marins ont été retirées.
- `mapdata_img.cpp` et `nodfile.cpp` évitent des dépendances inutilisées du programme amont.
- Les espaces de fin de ligne ont été retirés. Les modifications de code significatives sont signalées en tête de fichier.

L’intégration dans le planificateur et la projection à l’écran se trouvent dans [garminmap.cpp](../../garminmap.cpp). Les données IMG n’interviennent pas dans le graphe routier d’OffRoad Qt.
