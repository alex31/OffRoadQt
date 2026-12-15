# OffRoad Qt

**Préparez vos sorties à VTT, à moto ou à pied sur Linux, même hors connexion.** Ouvrez une trace GPX, modifiez un passage sur la carte, puis exportez le parcours pour OsmAnd ou imprimez un roadbook A4.

Le portage en **C++20, Qt 6 et OpenGL** permet un affichage plus rapide et plus fluide que le portage Java initial, en particulier lors du zoom et du déplacement de la carte. OpenGL réutilise le fond de carte en texture pendant que le processeur prépare les détails du nouveau cadrage. Le point sous la souris reste fixe pendant le zoom.

![Boucle VTT de 24,46 km autour de Foix, avec le sens de parcours, les étapes et le profil d’altitude](demonstration/qt/chemins-profil.png)

[Voir le zoom animé](demonstration/qt/zoom.mp4) · [Voir la modification d’une trace](demonstration/qt/glissement.mp4) · [Guide complet](qt/README.md) · [Essais sur les 13 départements d’Occitanie](demonstration/qt/validation.md)

## Compiler et lancer

Il faut un compilateur C++20, CMake 3.21 ou plus récent, Qt 6.4 ou plus récent, les en-têtes Boost 1.74 ou ultérieurs, OpenGL, EGL et zlib. La fenêtre exige **OpenGL 3.2** au minimum. La lecture des cartes, le routage et la création des GPX et des PDF fonctionnent sans JVM.

La version 0.5.1 ajoute le fond topographique Tracestrack à la recherche mondiale et aux cartes locales. La trace et les pistes s’affichent à 80 % d’opacité par défaut.

Sur Kubuntu 26.04, installez les dépendances puis compilez depuis la racine du projet.

```sh
sudo apt update
sudo apt install git build-essential cmake qt6-base-dev qt6-qpa-plugins \
    qt6-wayland qt6-translations-l10n libqt6svg6 libgl-dev libopengl-dev \
    libegl-dev zlib1g-dev libboost-dev libbz2-1.0 bzip2 qt6-webengine-dev qtkeychain-qt6-dev
make qt
./offroad-qt demonstration/qt/boucle-foix.gpx
```

QtKeychain est facultatif et permet de garder la clé Tracestrack dans le trousseau du bureau. Le module Qt WebEngine est facultatif. En son absence, l’explorateur IGN s’ouvre dans le navigateur habituel. Le dépôt contient les sources, les profils de routage et les parcours d’exemple. La première compilation ne télécharge rien. Pour ajouter OffRoad au menu KDE, exécutez `./offroad-qt --installer` depuis son emplacement définitif.

## Ajouter une carte

Pour chercher dans le monde, tapez **Ctrl+K**, saisissez par exemple `Andorre-la-Vieille`, puis **Maj+Entrée** ou cliquez sur le globe. Choisissez un résultat pour centrer la carte et télécharger automatiquement la région OsmAnd manquante. Les recherches pendant la frappe restent locales. La [recherche mondiale](qt/README.md#trouver-un-lieu-dans-le-monde) utilise [Photon](https://github.com/komoot/photon#demo-server). La première installation nécessite Internet. Ensuite, le fond détaillé et le calcul sont disponibles hors connexion.

**Fond** et **Cartes** affichent les sources disponibles autour du lieu choisi, dont les cartes Bayo et Garmin enregistrées qui couvrent ce point.

La boucle de Foix s’ouvre sans carte. Pour voir les chemins et recalculer la trace, ouvrez **Cartes** avec **Ctrl+G**, cochez **Ariège**, puis cliquez sur **Télécharger**. Le catalogue propose les 13 départements d’Occitanie et un fond mondial.

Vous pouvez aussi copier vos fichiers OsmAnd `.obf` dans `~/.OffRoad/maps/` puis cliquer sur **Actualiser**, ou choisir un autre dossier. Le fond mondial seul ne contient pas le réseau routable des cartes régionales.

## Lire un autre fond sans changer le routage

Ouvrez **Fond** en haut à gauche, ou utilisez **Ctrl+Alt+F**. Ajoutez un dossier de CD CartoExploreur (`.iso.bz2`, `.iso` ou `.byo`) ou sélectionnez un fichier Garmin TOPO `.img`. **F12** alterne entre les deux derniers fonds affichés sur la carte de travail. La sélection, le zoom et la trace restent en place. **Pistes** superpose les catégories OSM. Les cartes OBF restent la source du calcul.

Pour voir l’ombrage et les courbes de niveau, choisissez **Fond → OSM Topographique · Tracestrack**. Le bouton **Obtenir une clé sur Tracestrack** ouvre la [console du fournisseur](https://console.tracestrack.com/). L’[aide à la configuration](qt/README.md#utiliser-osm-topographique) explique les réglages et les échanges réseau. **OSM Standard** reste utilisable hors ligne avec les fichiers OBF.

Pour comparer avec les éditions IGN au **1:25 000** et au **1:100 000**, le même menu donne accès aux séries SCAN 25 et SCAN 100 du [visualiseur officiel](https://cartes.gouv.fr/aide/fr/guides-utilisateur/visualiseur-cartographique/partager-une-carte/). La vue intégrée s’ouvre à côté de la carte de travail ou dans une fenêtre séparée. Le centre et le zoom sont transmis au site lors de cette consultation. Le GPX reste local. Voir le [guide des fonds et des limites de la consultation en ligne](qt/README.md#changer-le-fond-de-carte).

## Préparer une boucle ou un trèfle

Pour une **nouvelle sortie**, placez le départ et au moins un passage, puis activez **Boucle** avec **Ctrl+L**. Lancez le calcul avec **Ctrl+Entrée**. Pour un **GPX existant** qui revient au départ, utilisez **Recalculer toute la trace** avec **Ctrl+Alt+R**.

Dans les deux cas, le moteur peut repasser par un carrefour pour former un huit ou un trèfle. Dès qu’un tronçon a été parcouru, il l’exclut de la suite du trajet, quel que soit le sens. Si les étapes et les voies autorisées empêchent de trouver un circuit sans reprise, OffRoad signale la difficulté. Déplacez par exemple une étape placée au fond d’une impasse. [Voir les exemples et les limites](qt/README.md#boucles-et-parcours-en-trèfle).

[Ouvrir le GPX de démonstration à Nîmes](demonstration/qt/trefle-nimes.gpx) · [Voir le circuit à trois pétales](demonstration/qt/trefle-nimes.png). Cette sortie de 10,51 km illustre le calcul sur carte. Vérifiez la signalisation et les accès avant toute sortie.

## Passer du vélo à la moto ou à la randonnée

1. Ouvrez un GPX. Dans le [volet de droite](demonstration/qt/chemins-profil.png), choisissez **Moto** avec **F7**, **Rando pédestre** avec **Maj+F3** ou **VTT** avec **F6**. Le trait d’origine reste visible.
2. Ajustez **Chemins autorisés**. Pour un essai en moto trail, décochez par exemple G4, G5, Sentier et Chemin équestre. Examinez aussi les groupes **Niv. VTT**, **Sol** et **Rando**. Chaque profil mémorise sa liste. Une catégorie décochée est exclue de tous les calculs, y compris si vous tirez la trace dessus.
3. Cliquez sur **Recalculer toute la trace** ou appuyez sur **Ctrl+Alt+R**. L’original apparaît en tirets bleus. La proposition verte porte les flèches de direction. Déplacez le curseur **Respect de la forme** ou choisissez directement un tracé dans la liste.
4. Maintenez **Espace** sur la carte pour comparer. **Ctrl+Maj+D** conserve le résultat dans une variante. **Ctrl+Entrée** remplace le parcours actif, **Échap** abandonne l’aperçu et **Ctrl+Z** annule la dernière modification validée.

![Adapter la boucle de Foix au profil Moto et comparer la forme et la longueur](demonstration/qt/boucle-foix-moto.png)

Le curseur privilégie la **distance totale à 0,5**, un compromis à **1** et la **forme à 2**. La valeur ne multiplie pas le kilométrage. L’écart moyen en mètres compare les points dans l’ordre du trajet. Contrôlez également les décalages du départ et de l’arrivée. Si aucune proposition complète n’est trouvée, la trace reste intacte.

Le [guide du recalcul](qt/README.md#adapter-toute-la-trace) explique les critères et les limites. **Recalculer les étapes** relie seulement les étapes du plan et peut faire disparaître les détours d’un relevé GPS.

## Tirer la ligne, corriger un point ou retirer un passage

À partir de **1 600 × 1 200**, les gestes sont identiques avec le panneau **Détails** ouvert ou replié. **Ctrl+T** affiche la liste des points et l’inspecteur. **F11** passe en plein écran. **Maj+F11** affiche la carte seule ou rétablit l’interface. **Maj+A** fait passer la trace et les pistes de 80 % à 50 % d’opacité pour lire le fond de carte. Un second appui rétablit les 80 %. **A** reste affecté au rattachement. **F8** recherche une commande et **Maj+F8** ouvre le guide hors ligne.

[Voir le même carrefour à 80 % et à 50 % d’opacité](demonstration/qt/validation.md#voir-le-chemin-sous-une-trace)

| Sur la carte | Résultat |
|---|---|
| Tirez la ligne | Le calcul suit la souris. Au relâchement, le dernier détour valide s’applique et un passage apparaît. |
| Cliquez, puis tirez le cercle blanc | Vous corrigez un seul relevé GPS. **Tous les points** affiche les autres poignées. **Ctrl+clic** insère un point et **Ctrl+glisser** force le calcul. |
| Cliquez, puis faites **Maj+clic** plus loin | A et B encadrent la zone à modifier. Faites glisser les étiquettes pour ajuster les bornes. Le profil d’altitude permet de les choisir à un croisement. |
| Tirez le losange P1 | Vous déplacez un passage imposé. Cliquez dessus pour le retirer avec recalcul ou le libérer en gardant la géométrie. |
| Tirez une étoile | Seul le repère libre change de place. Son menu propose **Passer par ici en gardant le repère**. |
| **Maj+glisser** ou glisser sur le fond | Vous déplacez la carte. Le cadenas suspend le glissement des points et du trait. |

![Sélection de la portion 410 à 697 et retrait du passage P1](demonstration/qt/passage-foix.png)

Pour enlever un détour, maintenez le pointeur sur **Retirer le passage** pour [voir le résultat](demonstration/qt/retrait-foix.png). Pour raccourcir un GPX sans passage imposé, choisissez A et B puis appuyez sur **S**. **R** conserve les passages intérieurs par défaut. **Maj+R** permet de choisir les réglages. **Ctrl+E** ouvre le brouillon **Passages A–B**. **Échap** libère les bornes hors opération.

## Essayer un raccourci autour de Foix

```sh
./offroad-qt demonstration/qt/variantes-foix.orqt
```

[Ce projet](demonstration/qt/variantes-foix.orqt) contient la boucle de référence de **24,46 km**, une variante VTT de **19,45 km** et un parcours de **21,07 km** après retrait d’un aller-retour. **F10** affiche le tableau avec les distances, le dénivelé, les niveaux connus et la part de chaque revêtement. Un double-clic active la variante à modifier. **Maj+F** cadre les tracés visibles.

![Trois variantes superposées autour de Foix et tableau des écarts](demonstration/qt/atelier-variantes.png)

Pour [refaire le raccourci](demonstration/qt/atelier-raccourci.png), activez la boucle de référence. Dans **Détails → Points**, saisissez les bornes **410** et **697**, puis tapez **F6**, **S** et **C**. **Ctrl+Maj+D** conserve la proposition comme variante indépendante. Un **clic droit sur une voie** permet de l’exclure des prochains calculs.

- [Sélectionnez plusieurs passages](demonstration/qt/atelier-plages.png) avec **Ctrl+glisser** depuis le fond de carte. **Ctrl+Maj** ajoute un rectangle et **Ctrl+Alt** le soustrait. Les plages restent séparées, y compris dans le presse-papiers. **Ctrl+C** copie, **Ctrl+V** remplace les plages de destination et **Ctrl+Maj+V** ajoute les morceaux en tronçons distincts.
- Avec **Ctrl+Alt+O**, superposez d’autres GPX. **Ctrl+Alt+C** parcourt les couleurs de pente, de difficulté VTT, de revêtement et d’accès. **Ctrl+Alt+M** télécharge les dalles du [modèle de terrain IGN](https://www.data.gouv.fr/datasets/rge-alti-r) pour consulter les altitudes hors ligne sans déplacer les points.
- **Ctrl+Alt+P** enregistre un fichier `.orqt` avec les variantes, les historiques et les exclusions. **Ctrl+Maj+P** le rouvre. Les cartes et les dalles restent séparées. Pour le téléphone, exportez le GPX actif avec **Ctrl+S**.

**Maj+F8** ouvre le guide hors ligne. Les [exercices sur les projets et les sélections](qt/atelier.md) peuvent aussi se lire sans lancer le programme.

## Éditer une trace

Le [guide complet des points et tronçons](qt/edition.md) précise les raccourcis et les types de points. **Ctrl+T** donne accès aux propriétés détaillées, au filtrage et au découpage.

- **Réorganiser la sortie** — scindez un tronçon avec **Alt+←** ou **Alt+→**, déplacez-le dans la liste et reliez-le au suivant en ligne droite avec **J** ou par le réseau avec **Ctrl+Alt+J**. **Maj+R** permet de changer de profil sur une portion. **G** ouvre le filtre GPS et **F9** l’analyse.
- **Revenir en arrière** — **Ctrl+Z** et **Ctrl+Y** fonctionnent aussi après avoir quitté l’édition. Dans [Historique](demonstration/qt/historique.png) (**Ctrl+H**), retirez une retouche et ses dépendances en [gardant les modifications indépendantes](demonstration/qt/historique-apres.png). Pour retrouver l’historique après fermeture, enregistrez le projet.
- **Exporter** — **Ctrl+S** enregistre une copie GPX et protège le fichier d’origine. **Ctrl+B** ouvre le roadbook pour l’annoter, l’imprimer ou [produire un PDF](demonstration/qt/vtt-ariege.pdf).

## Lire le terrain

Les chevrons indiquent le sens du parcours. La [légende](demonstration/qt/legende-pistes.png) explique les grades de piste, la [difficulté VTT](demonstration/qt/legende-vtt.png) et l’état du sol. Le profil affiche les altitudes minimale et maximale du parcours complet et se recalcule après chaque modification. Les pointillés indiquent des altitudes estimées à partir des cartes locales.

La cotation décrit les données disponibles dans la carte. Les pistes sans indication de grade sont regroupées sous **G?**. La difficulté VTT n’est pas une cotation moto. Les calculs ordinaires évitent les accès privés. Tirer la ligne peut faire passer le trajet sur une voie privée. Les [hachures rouges](demonstration/qt/acces-prive.png) signalent ces accès pour permettre de [les contourner](demonstration/qt/contournement.png). Vérifiez sur place les restrictions et les panneaux. Les exemples sont des essais sur carte.

## Utiliser le terminal et lancer les tests

Pour lire les caractéristiques d’un GPX et créer un PDF, aucune carte ni fenêtre graphique n’est nécessaire.

```sh
./offroad-qt --info demonstration/vtt-ariege.gpx
./offroad-qt --pdf roadbook.pdf demonstration/vtt-ariege.gpx
```

Avec la carte de l’Ariège, calculez un itinéraire VTT en demandant d’éviter les gués.

```sh
./offroad-qt -p vtt --sans-gues --gpx sortie.gpx 42.963,1.606 42.918,1.582
./offroad-qt -p moto --adapter 1 --info --gpx foix-moto.gpx demonstration/qt/boucle-foix.gpx
./offroad-qt -p rando --adapter 2 --info demonstration/qt/boucle-foix.gpx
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

OffRoad Qt est un portage indépendant pour Linux du projet communautaire [OffRoad](https://sourceforge.net/projects/offroadosm/). Les sources propres au projet sont sous [GNU GPL version 3 ou ultérieure](LICENSE). Le [lecteur IMG adapté de GPXSee](qt/vendor/gpxsee/README.md) est sous GPL version 3 uniquement. L’ensemble qui intègre ce lecteur est distribué sous GPL version 3. Les [profils de routage](resources/routing/routing.xml) proviennent d’[OsmAnd-resources](https://github.com/osmandapp/OsmAnd-resources/tree/1e2d2069fca91186238640fccea403053d1c4d40) et sont accompagnés de [leur licence](resources/LICENSE). Voir aussi les [sources de référence](qt/README.md#provenance).

Cartographie et données des démonstrations © [les contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright).
