# OffRoad Qt · validation sous Linux

Essais des 12 et 13 décembre 2026 sous Kubuntu 26.04 x86_64, Qt 6.10.2, GCC 15.2 et CMake 4.2.3. La commande `make paquet-qt` regroupe le binaire et les sources dans une archive Linux. Voir [le guide du portage](../../qt/README.md).

[Voir la fenêtre VTT](apercu-vtt.png) · [Voir la fenêtre enduro](apercu-enduro.png)

## Historique de la session

[M1 sélectionnée et M3 en retrait](historique.png) · [M2 seule après suppression](historique-apres.png)

Les captures montrent trois recalculs locaux de la [trace VTT d’Ariège](../vtt-ariege.gpx). M1 évite un gué, M2 impose un passage plus loin sur le parcours et M3 reprend une partie du détour de M1. Les distances indiquées dans le panneau sont celles du parcours au moment de chaque retouche.

| État | Distance | Résultat |
|---|---:|---|
| GPX initial | 11,57 km | 543 points |
| M1 | 12,49 km | 23 points de plus |
| M1 puis M2 | 14,54 km | M2 commence au km 7,15 |
| M1 puis M2 puis M3 | 15,43 km | M3 dépend de M1 |
| Suppression de M1 et M3 | 13,62 km | M2 commence désormais au km 6,23 |

Le GPX obtenu est identique octet pour octet au résultat de M2 appliquée seule à la trace d’origine. **Ctrl+Z** restaure les trois opérations, **Ctrl+Y** rétablit la suppression. Un autre essai reproduit ce contrôle avec trois glissements du bouton gauche, en entrant et en sortant de l’édition entre les gestes. Le troisième déplace le repère du premier. Là aussi, le résultat de la suppression est identique à celui du deuxième geste isolé.

Les contrôles couvrent également une modification liée à deux branches, des bornes entre deux points, un GPX brut à plusieurs tronçons, les étapes déplacées, les notes du roadbook, le recalcul complet et la reprise d’un brouillon après ouverture d’un autre GPX. Une série de 82 déplacements vérifie l’accès aux lignes profondes de l’arbre. En désactivant le cache des anciennes géométries, on retrouve les mêmes octets. L’interruption d’une reconstruction et le refus d’un raccord incohérent gardent l’état précédent.

Un essai complémentaire a repris les points de la trace d’Ariège puis ajouté le retour sur ces mêmes points en sens inverse. Deux détours concernent l’aller et deux le retour, aux mêmes endroits. Les quatre retouches ont été appliquées dans les 24 ordres possibles. Dans chacun des 96 cas de suppression individuelle, le GPX est identique à celui qui résulte des trois autres retouches appliquées dans le même ordre. L’annulation et le rétablissement de chaque suppression ont également été vérifiés.

Les onze tests d’historique passent avec Breeze aux échelles 125 % et 200 %. Les six scénarios de fenêtre passent également avec le composant OpenGL de l’application sur un écran EGLFS virtuel, en OpenGL 3.2 avec Mesa llvmpipe.

## Sens du parcours et classes de chemins

[Boucle près de Foix](sens-boucle.png) · [GPX de cette boucle](boucle-foix.gpx) · [Grades de piste en Ariège](legende-pistes.png) · [Cotation VTT dans le Gard](legende-vtt.png)

Les chevrons sont placés en pixels à l’écran. Le contrôle vérifie les quatre branches d’un croisement, une boucle en huit, deux passages en sens opposés sur une même voie, les coupures entre tronçons et le zoom sur une ligne dont les deux extrémités sont hors champ. La boucle de 24,46 km est un exemple de calcul sur carte. Elle n’a pas été reconnue sur place.

Sur cette boucle de 1 141 points, le placement des chevrons seul a pris 0,12 ms en médiane et 0,18 ms au 95ᵉ percentile. La mesure porte sur 201 vues de 1 081 × 667 pixels avec trois niveaux de zoom d’amplitude, hors projection des coordonnées, dessin et présentation OpenGL.

La [fenêtre de réglage](chemins-autorises.png) montre un exemple de préférences VTT. Les cases sont exclusives. La mémorisation séparée du VTT et de l’enduro, l’annulation de la fenêtre et la réinitialisation ont été testées dans une configuration temporaire. La carte et la légende emploient la même définition des traits. Le contrôle de rendu vérifie aussi le retour à l’image initiale après plusieurs changements rapides de lecture.

| Calcul complet sur les OBF locaux | Réglage initial | Classe réservée au glissement | Nouveau trajet |
|---|---:|---|---:|
| VTT en Ariège | 11,57 km | G5, soit environ 1 075 m sur la référence | 10,13 km sans G5 |
| Enduro dans l’Hérault | 23,32 km | G3, soit environ 2 099 m sur la référence | 12,82 km sans G3 |

Le calcul privilégie certains chemins et les points sont projetés sur le réseau admissible. Ces distances ne mesurent donc pas à elles seules la qualité du parcours. Les contrôles vérifient les classes de chaque segment.

Dans un autre essai en Ariège, les pistes sans grade sont placées en **Exception**. La proposition entre deux bornes les évite. En [tirant la trace](exception.png) vers le même passage, le moteur les utilise et signale la catégorie à vérifier. On décoche ensuite les sentiers. Un glissement directement sur un sentier permet encore de l’emprunter et de rejoindre les tronçons nécessaires de cette classe. Après relâchement, les règles ordinaires restent actives. Ctrl+Z restitue le GPX initial.

## Raccords du glissement et accès privés

[Passage privé après glissement](acces-prive.png) · [Contournement après recalcul classique](contournement.png) · [Zone privée et légende](zone-privee.png)

Le test d’Ariège part d’un calcul VTT de 2,59 km sur des voies sans balise d’accès privé. En tirant la trace sur un sentier marqué `access=private`, la proposition passe à 0,88 km. La fiche signale l’accès privé, les hachures suivent le tracé et les attributs du segment sont relus dans le GPX. En recalculant la même portion entre ses deux bornes, sans tirer le tracé, on retrouve le trajet de 2,59 km. Ces essais de logiciel ne vérifient aucune autorisation de circulation.

En enduro dans l’Hérault, une borne automatique située sur une piste écartée du calcul est rapprochée du point saisi, en laissant le reste de la trace intact. Quand la souris vise directement la piste, la borne d’origine redevient utilisable. En revenant à la position précédente, les mêmes règles et le même raccord sont retrouvés. Si les deux bornes ont été choisies manuellement, elles restent fixes et le message précise le numéro du repère trop éloigné.

Une série complémentaire de 107 gestes simulés sur une trace GPS locale a donné 104 propositions valides contre 89 avant modification. Les 10 erreurs de raccord ont disparu sur cet échantillon. Les trois refus restants concernent des positions de souris situées à plus de 30 m du réseau au zoom testé. La trace d’essai personnelle est conservée hors du projet.

La suite d’interface a aussi été exécutée sur une surface virtuelle EGLFS avec OpenGL 3.2, Mesa llvmpipe et le thème Breeze. L’ouverture du menu dès le démarrage a été répétée dix fois. Les essais hors écran ont couvert le zoom d’interface à 125 % et 200 %. Le bureau Wayland physique reste à vérifier.

## Zoom OpenGL

[Voir les 6 secondes de zoom avant et arrière](zoom.mp4) sur la [trace VTT d’Ariège](../vtt-ariege.gpx). Les événements de molette visent le même point de la trace. La vidéo enregistre la fenêtre Qt sur un écran virtuel de 1 440 × 920 pixels. Le widget OpenGL et les contrôles Qt sont visibles ensemble.

Sur cet essai, le premier cran est passé du niveau 13,25 au niveau 14,25 en 208 ms avec 12 positions intermédiaires distinctes. Sur l’aller-retour de quatre niveaux, le décalage maximal mesuré sous le pointeur est resté inférieur à 0,04 pixel logique. Les tests couvrent les crans rapprochés, l’inversion pendant le mouvement, le changement de point visé, les touches et boutons de zoom, les limites et l’interruption par déplacement de la carte.

La fenêtre a été testée avec `QOpenGLWidget` sous EGLFS, sur une surface EGL virtuelle avec Mesa llvmpipe. Les essais ont réussi avec OpenGL 4.6 et avec le pilote limité à OpenGL 3.2 et GLSL 1.50. Avec OpenGL 3.1 ou sans contexte graphique, l’application affiche une erreur et sort avec le code 1. Le GPU physique et le bureau Wayland de l’utilisateur restent à vérifier.

Un essai séparé à Toulouse au niveau 14 a présenté 121 vues d’un même fond avec un seul transfert de texture. À l’échelle initiale, les pixels OpenGL correspondent exactement au fond original recadré à 100 %, 125 % et 200 %. Avec llvmpipe à 100 %, la médiane des 120 changements d’échelle du fond seul est de 0,44 ms sous OpenGL et de 0,45 ms avec QPainter. Ces mesures excluent le premier transfert, la trace et les autres éléments de la fenêtre. Elles ne prédisent pas les performances sur carte graphique.

### Préparation du fond sur le processeur

Le dessin des routes se répartit sur six bandes au maximum à partir du zoom 13. Ces mesures du 12 décembre précèdent le nouveau style des chemins. Le tableau donne les médianes de onze rendus par version après chauffe, en alternant les versions sur les mêmes OBF. L’image de 1 220 × 960 pixels inclut la marge de 80 pixels sur chaque côté, avec **Pistes** activé et une échelle de 100 %. Chaque image chronométrée a été comparée pixel par pixel à la référence.

| Vue | Zoom | Avant | Après |
|---|---:|---:|---:|
| Toulouse | 13 | 193,8 ms | 114,1 ms |
| Toulouse | 14 | 140,0 ms | 80,0 ms |
| Toulouse | 15 | 168,3 ms | 126,6 ms |
| Foix | 13 | 97,3 ms | 74,5 ms |
| Foix | 14 | 58,8 ms | 43,4 ms |
| Foix | 15 | 45,0 ms | 34,5 ms |

Une deuxième comparaison de la version finale a couvert 100 vues supplémentaires autour de sept points d’Occitanie, avec des zooms de 13 à 19, **Pistes** activé ou désactivé et des facteurs d’échelle de 1 à 2,25. Aucune différence de pixel n’a été relevée après chauffe.

## Recalcul en maintenant le bouton gauche

[Démonstration de 8 secondes](glissement.mp4) · [Bouton maintenu](glissement-vtt.png) · [Après le relâchement](glissement-apres.png) · [GPX modifié](glissement-vtt.gpx)

Le test tire la [trace VTT d’Ariège](../vtt-ariege.gpx) du premier gué vers un chemin voisin. Le parcours de 11,57 km et trois gués cartographiés devient un trajet de 12,40 km et deux gués. La capture montre le calcul Qt réel sur les OBF locaux. Qt Test simule le bouton maintenu et le déplacement du pointeur sur un écran virtuel. Le relâchement produit une seule opération. Ctrl+Z restitue les octets du GPX initial.

Le moteur limite le lancement des recherches à une toutes les 32 ms pendant le mouvement. Il conserve uniquement la dernière position en attente. Le relâchement transmet la position finale sans attendre la prochaine échéance. Le calcul se fait en arrière-plan et la fusion avec le GPX une seule fois après le relâchement. La fréquence visible dépend de la taille de la recherche et de la machine.

Un essai distinct sur les 13 départements a comparé cinq positions du passage mobile pour chacun des 26 cas VTT et enduro. Les 130 résultats du moteur avec réutilisation des voies ont concordé avec le calcul indépendant. Le temps médian de calcul seul, hors affichage et fusion, était de 8,93 ms à la première position puis de 2,49 ms aux quatre suivantes sur cette machine. Chaque essai utilisait uniquement la carte du département concerné.

Les contrôles couvrent aussi les mouvements rapides, la dernière position reçue au relâchement, un dernier point inaccessible, une absence totale de solution, la perte de la souris, Échap, le déplacement de la carte avec Maj, les étapes, les tronçons séparés, les traces sans extensions et les trajets calculés dans la fenêtre. La session Wayland réelle reste à vérifier.

Le test de redémarrage part d’un fichier de préférences temporaire contenant `directDrag=false`. À l’ouverture, tirer la trace modifie le parcours et laisse la carte fixe. Après une suspension dans **Options**, **Ctrl+E** permet encore de tirer la ligne. La réouverture de la fenêtre rétablit le glissement direct.

## Échelle du profil d’altitude

Le test utilise une copie en mémoire du [parcours d’Ariège](../vtt-ariege.gpx). Il place les deux altitudes extrêmes, −12 m et 1 600 m, dans la zone qui sera remplacée. Le zoom, la sélection et la proposition de détour laissent ces bornes intactes. Après application, le profil complet s’étend de 378,8 m à 1 269 m. Le contrôle vérifie les bornes après **Ctrl+Z**, **Ctrl+Y** et suppression du détour dans l’historique.

Une autre copie ne conserve qu’une altitude. L’essai vérifie que les altitudes des voies OBF complètent le profil sans modifier le GPX, puis ajoute un tronçon hors couverture pour contrôler l’absence d’interpolation entre les tronçons. Les contrôles incluent un dénivelé inférieur au mètre, une trace plate, une mesure isolée, un GPX sans altitude et un changement de parcours pendant la lecture des cartes.

## Modification d’une portion de GPX

Sur la [trace VTT d’Ariège](../vtt-ariege.gpx), l’évitement des gués a été activé uniquement du km 1,76 au km 4,12. [Voir la comparaison avant validation](portion-vtt.png) · [Ouvrir le GPX modifié](portion-vtt.gpx) · [Lire le roadbook modifié](portion-vtt.pdf)

| Mesure | Original | Après validation |
|---|---:|---:|
| Portion choisie | 2,36 km | 3,28 km |
| Trace complète | 11,57 km | 12,49 km |
| Points de trace | 543 | 566 |
| Gués cartographiés sur la trace | 3 | 2 |

Les 117 premiers points et les 327 derniers gardent les mêmes coordonnées et altitudes. Les deux gués extérieurs à la sélection se trouvent toujours sur la trace. La variante en enduro testée dans l’Hérault utilise les bornes 1,14 et 9,72 km et un passage intermédiaire. Les deux GPX exportés ont été relus et leurs indices de segments vérifiés.

Les tests Qt simulent la sélection sur la carte et sur le profil, le déplacement d’une borne et d’un passage, la comparaison, le refus d’un raccord trop éloigné, l’annulation, le rétablissement, la conservation de notes hors sélection et l’export dans un nouveau fichier. Un GPX à plusieurs tronçons vérifie la conservation des données hors sélection et le refus d’une modification à cheval sur une coupure.

Pour ouvrir la proposition VTT dans l’éditeur, depuis la racine du projet, utiliser la commande suivante.

```sh
./offroad-qt -p vtt --sans-gues --portion 1.76:4.12 demonstration/vtt-ariege.gpx
```

## Cartes et itinéraires

Les 13 empreintes SHA-256 correspondent aux [OBF de référence du 1er décembre](../occitanie.md). Pour chaque ligne, le binaire natif n’a reçu que le fichier du département. Les points sont ceux du [tableau des cas d’essai](../../qt/occitanie.tsv). Chaque GPX calculé a été relu par le lecteur C++ et par le lecteur indépendant du roadbook existant. Les 26 exports ont conservé leur profil et leur géométrie à moins d’un mètre de différence de longueur cumulée.

Les valeurs Java viennent des mesures de départ, conservées dans le projet. Les distances sont en kilomètres. Les colonnes de comparaison sont arrondies à 10 m. Elles coïncident dans 23 cas sur 26. Une égalité de distance ne suffit pas à démontrer l’identité des tracés.

| Département | VTT Qt | VTT Java | Enduro Qt | Enduro Java |
|---|---:|---:|---:|---:|
| Ariège | 11,57 | 11,57 | 12,91 | 12,91 |
| Aude | 6,29 | 6,29 | **7,05** | 6,91 |
| Aveyron | 9,28 | 9,28 | 12,58 | 12,58 |
| Gard | 5,57 | 5,57 | **8,35** | 8,36 |
| Gers | 7,21 | 7,21 | 7,41 | 7,41 |
| Haute-Garonne | 5,07 | 5,07 | 22,68 | 22,68 |
| Hautes-Pyrénées | 9,07 | 9,07 | 10,51 | 10,51 |
| Hérault | 14,55 | 14,55 | 23,32 | 23,32 |
| Lot | **11,33** | 11,30 | 25,79 | 25,79 |
| Lozère | 8,48 | 8,48 | 9,98 | 9,98 |
| Pyrénées-Orientales | 6,95 | 6,95 | 8,72 | 8,72 |
| Tarn | 8,21 | 8,21 | 9,27 | 9,27 |
| Tarn-et-Garonne | 6,58 | 6,58 | 7,66 | 7,66 |

## Traces de démonstration

Pour les quatre fichiers disposant d’une référence GPX complète, la comparaison associe les points de trace successifs après retrait des doublons consécutifs de position. La référence VTT sans gués contient deux fois la position finale. L’écart maximal ci-dessous porte sur les coordonnées écrites dans les GPX, après arrondi à sept décimales. Il ne mesure pas la précision réelle des cartes ou d’un GPS.

| Cas | Distance Qt | Points du GPX Qt | Écart maximal | Fichiers natifs |
|---|---:|---:|---:|---|
| Ariège, VTT, trois gués cartographiés | 11,57 km | 543 | 1,2 cm | [GPX](vtt-ariege.gpx) · [PDF](vtt-ariege.pdf) |
| Ariège, VTT avec évitement, aucun gué cartographié | 12,50 km | 531 | 1,2 cm | [GPX](vtt-ariege-sans-gues.gpx) · [PDF](vtt-ariege-sans-gues.pdf) |
| Hérault, enduro moto | 23,32 km | 1 042 | 2,0 cm | [GPX](enduro-herault.gpx) · [PDF](enduro-herault.pdf) |
| Toulouse, voiture avec étape | 4,85 km | 294 | 3,5 cm | [GPX](toulouse.gpx) · [PDF](toulouse.pdf) |

Ces écarts sont arrondis au millimètre supérieur. Les segments, les consignes et le dénivelé brut peuvent varier. En Ariège avec évitement, le cumul natif donne environ 1 149 m de montée contre 1 152 m sur la référence.

En enduro dans l’Hérault, l’accès moto est à vérifier en particulier sur 9,19 km. Les deux points demandés se trouvent à 237 et 94 m du réseau retenu. En Ariège, la destination est à 117 m. Les traits de raccord restent hors de la trace exportée. Ces parcours sont des essais techniques sans vérification sur place. Vérifier les restrictions et panneaux pour l’ensemble d’une sortie moto.

## Autres contrôles

- Qt Test a rapporté 93 réussites, zéro échec et zéro cas ignoré, dans le dossier de développement puis dans une copie reconstruite à partir du paquet. Le contrôle distinct des textures OpenGL a réussi dans les deux cas. L’archive est accompagnée d’une empreinte SHA-256 dans le dossier `paquets/`.
- La fermeture de la fenêtre pendant un glissement a été vérifiée avant le relâchement du bouton. La carte abandonne le geste avant que Qt ne désactive la fenêtre. La suite complète a aussi réussi avec AddressSanitizer et UndefinedBehaviorSanitizer, détection des fuites désactivée.
- Le trajet voiture entre Toulouse et Montauban mesure 52,73 km. Le calcul en enduro donne 61,64 km, contre 63,81 km dans la comparaison Java. Sans la carte de Tarn-et-Garonne, la destination est refusée.
- Toulouse–Saint-Gaudens mesure 96,06 km en voiture. La référence Java annonçait 96,09 km.
- Les sept profils ont été essayés dans la fenêtre. Les tests Qt couvrent aussi les clics, le déplacement d’un repère, le zoom sous le pointeur, les étapes, la boucle, le changement de profil, l’annulation du calcul, le glisser-déposer GPX et les notes du roadbook.
- Les captures PNG proviennent du greffon Qt hors écran avec Breeze. Le contrôle à 900 × 600 vérifie notamment que le message d’accès ne recouvre pas les statistiques. L’affichage dans une session Wayland réelle, l’impression sur papier et l’ouverture du GPX dans OsmAnd sur un téléphone restent à contrôler.
- Un ZIP de test a été constitué avec la vraie carte d’Ariège. L’extraction conserve les octets, refuse une archive altérée, respecte une annulation et protège le fichier déjà installé. Le téléchargement HTTPS depuis la fenêtre n’a pas été essayé en ligne.
- L’archive a été extraite dans un chemin contenant des espaces. Le binaire autonome a calculé et exporté un parcours avec un répertoire personnel isolé, un chemin de commandes vide et aucun JDK utilisable par les variables d’environnement. La recompilation à partir des sources extraites a produit un GPX, un relevé JSON et une capture PNG identiques octet pour octet. La configuration KDE a été vérifiée uniquement dans un répertoire XDG temporaire.

## Refaire les essais

Depuis le dossier de développement, avec les cartes affichées dans **Ctrl+G**, utiliser un répertoire de résultats neuf. Les tests automatisés recherchent les OBF dans `~/.OffRoad/maps/`.

```sh
make test-qt
./qt/build/offroad-testtexture
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests traceDirection trailClasses trailAccess trailLegendMap trailRoute trailPreferences trailDragOnly enduroException earlyOptions
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests pointedProfiles privateRouting privateMap privateGesture dragGapMessages
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests openGLRequired animatedZoom rapidZoom zoomInterruptions
QT_QPA_PLATFORM=offscreen qt/build/offroad-tests occitanie references multiLeg
mkdir essais-qt
./offroad-qt --capture essais-qt/foix.png --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt --gpx essais-qt/foix.gpx --pdf essais-qt/foix.pdf --sans-gues 42.963,1.606 42.918,1.582
./offroad-qt -p enduro --info --gpx essais-qt/salagou.gpx 43.6541,3.333 43.6628,3.379
```
