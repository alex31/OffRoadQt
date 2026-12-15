# Projets et variantes dans OffRoad Qt

Cette aide concerne la version locale 0.5.1. **F11** passe en plein écran. **Maj+F11** affiche la carte seule et rétablit l’interface à la deuxième pression. **Maj+A** fait passer la trace et les pistes de 80 % à 50 % d’opacité et inversement. **Ctrl+T** déplie les détails du parcours. **F8** recherche une commande d’édition. **Maj+F8** ouvre ce guide.

## Essayer les trois variantes de Foix

Depuis le dossier du programme, lancez la commande suivante ou déposez le fichier de projet dans la fenêtre.

```sh
./offroad-qt demonstration/qt/variantes-foix.orqt
```

**F10** affiche ou masque le tableau **Comparer**. Double-cliquez sur une ligne pour rendre le parcours actif. Cliquez sur **Isoler**, puis sur **Tout afficher**, pour comparer les différences. **Maj+F** cadre les parcours visibles.

| Variante | Distance | Montée estimée |
|---|---:|---:|
| Boucle de référence | 24,46 km | 1 191 m |
| Raccourci VTT | 19,45 km | 898 m |
| Sans l’aller-retour | 21,07 km | 1 032 m |

Les exemples utilisent la carte d’Ariège de décembre 2026 et les estimations d’altitude disponibles sur les voies. Un modèle de terrain installé, d’autres cartes ou d’autres préférences peuvent modifier les résultats. Pour regarder le projet, les GPX et leurs historiques sont déjà inclus. Pour recalculer sur les chemins, installez la carte départementale dans **Ctrl+G**.

Le projet s’ouvre sur le **raccourci VTT**. Chaque variante dispose d’un historique indépendant. Utilisez **Projet → Enregistrer le projet sous** pour travailler sur une copie. Les parcours servent d’exercices et n’ont pas été reconnus sur le terrain.

## Partir d’un lieu dans un nouveau projet

Avec **Ctrl+K**, saisissez `Andorre-la-Vieille`. Cliquez sur le globe ou tapez **Maj+Entrée** pour interroger OpenStreetMap via Photon. Choisissez le lieu puis laissez OffRoad installer la carte régionale si elle manque. La case **Aperçu OSM en ligne** permet de voir les rues pendant le téléchargement. Le repère **+** place le point sur le parcours.

Ouvrez **Fond** ou **Ctrl+G** pour voir les cartes disponibles à cet endroit. Si un fichier Garmin couvre la ville, vous pouvez l’afficher et garder le calcul sur le réseau OSM. Pour une traversée vers la France, cherchez également `Ax-les-Thermes` pour disposer des deux cartes régionales. Pour les détails, consultez [la recherche mondiale et les échanges réseau](README.md#trouver-un-lieu-dans-le-monde).

Pour vérifier la forme du terrain, choisissez **Fond → OSM Topographique**. Le [guide Tracestrack](README.md#utiliser-osm-topographique) explique comment obtenir et saisir votre clé personnelle. **F12** permet de comparer avec le fond précédent.

## Raccourcir une portion

1. Activez **Foix · boucle de référence** dans **Comparer**, puis **Points**. Si vous ne voyez que les étapes, désactivez **Étapes**. Affichez les points via **Outils → Affichage** si nécessaire.
2. Choisissez **VTT** avec **F6** ou **Moto** avec **F7** ou **Rando pédestre** avec **Maj+F3**. Sur un GPX brut, vérifiez que le sélecteur indique le bon profil.
3. Sélectionnez un passage en glissant sur le profil. Pour refaire l’exemple en VTT, indiquez **410** et **697** dans les deux champs Nº à droite. Validez chaque valeur par **Entrée**.
4. Cliquez sur **Raccourcir** ou tapez **S**. Le calcul choisit la distance comme critère de recherche. Il conserve les deux raccords et ne force pas les étapes intermédiaires. Il respecte le profil, les sens uniques, les règles de chemins, les interdictions connues et les exclusions du projet.
5. Tapez **C** pour voir les deux variantes. Le tronçon d’origine de 7,10 km est remplacé par une liaison de 2,09 km. Le gain est de **5,01 km**. Maintenez **Espace** sur la carte pour revoir l’original.
6. **Ctrl+Entrée** applique le résultat au document courant. **Conserver en variante** crée une branche indépendante. **Échap** abandonne l’aperçu.

**Autre essai.** Sur la référence intacte, choisissez **465 à 622**. Les deux points correspondent au même carrefour. **S** élimine l’aller-retour de 3,39 km en reprenant la voie de sortie au même endroit. Cette commande refuse de supprimer un circuit entier refermé sur lui-même.

**R** privilégie le profil habituel. **Maj+R** règle la portée et les évitements. **S** recherche une liaison plus courte et écarte les changements qui ne gagnent pas au moins un mètre ou demandent un raccord direct hors réseau. Un passage autorisé par le calcul peut être difficile, fermé sur place ou mal renseigné.

## Créer une boucle sans reprendre le chemin de l’aller

Pour visualiser le résultat avant de commencer, ouvrez `demonstration/qt/trefle-nimes.gpx`. La carte du Gard affiche les voies autour du parcours. Les points P2 et P4 correspondent au carrefour du départ.

1. Dans le plan d’une nouvelle sortie, posez un départ et un point de passage. Cliquez sur **Boucle** ou tapez **Ctrl+L**. L’arrivée déjà posée devient la dernière étape.
2. Choisissez les chemins admis pour l’activité et lancez le calcul avec **Ctrl+Entrée**. Le logiciel réserve les tronçons déjà utilisés. Un croisement commun est possible. Si une étape se trouve dans une impasse, examinez le décalage du raccord ou déplacez cette étape en cas de refus.
3. Pour un huit, placez le départ A, un passage B, à nouveau A puis C. Laissez **Boucle** ajouter le retour final vers A. Il faut quatre branches utilisables au centre. Pour trois pétales, ajoutez à nouveau A puis D. Il faut alors six branches.
4. Si vous avez déjà un GPX en boucle, utilisez directement **Ctrl+Alt+R**. L’original apparaît en tirets bleus. Le vert fléché représente l’unique parcours proposé. **Espace** montre l’original, **Ctrl+Entrée** remplace la trace et **Ctrl+Z** annule la validation.

## Préparer une variante pour un autre profil

1. Activez le parcours de référence. Dans **Chemins autorisés** à droite, choisissez **Moto**. Pour essayer les variantes, décochez les pistes G4 et G5, les sentiers et les chemins équestres. Les autres profils conservent leurs listes.
2. Cliquez sur **Recalculer toute la trace** ou tapez **Ctrl+Alt+R**. Laissez le moteur traiter chaque tronçon. Une carte OBF routable est nécessaire.
3. Déplacez le curseur **Respect de la forme** de 0,5 à 2. Comparez les kilomètres, l’écart moyen de forme et les décalages au départ et à l’arrivée. Utilisez la liste déroulante pour examiner chaque tracé. Cliquez sur **1 · Équilibre** pour revenir au compromis.
4. Conservez un résultat avec **Ctrl+Maj+D**. **F10** permet de comparer les variantes. Pour essayer **Rando pédestre**, revenez à la variante d’origine avant de changer de profil.
5. Pour ne modifier qu’un passage, fixez les bornes A et B par clic puis **Maj+clic**. **R** recalcule le passage en conservant les étapes. **S** recherche une liaison plus courte.

Le chapitre **Adapter toute la trace** détaille les limites du calcul. En cas de refus, la trace d’origine reste disponible. Vérifiez les mentions d’accès sur la carte.

## Exclure une voie du routage

Un chemin est barré ou impraticable. Zoomez sur une section éloignée des carrefours, puis faites un **clic droit sur la voie** et choisissez **Exclure cette voie**. Le nom proposé aide à vérifier la cible. La voie apparaît en rouge avec un panneau d’interdiction.

Le réglage porte sur l’identifiant OSM de la voie choisie, dans les deux sens et pour tous les profils du projet. Une longue piste peut être découpée en plusieurs voies. Ajoutez alors les exclusions utiles. Le trait déjà validé reste visible. Sélectionnez la portion à contourner puis utilisez **R** ou **Maj+R**, en plaçant les deux bornes hors de la voie exclue. Le glissement en direct respecte aussi ces exclusions.

**Exercice.** Ouvrez `demonstration/vtt-ariege.gpx`. Dans **Points**, atteignez le nº **196** avec **Ctrl+J**, puis **C**. Cliquez avec le bouton droit sur le chemin. Les essais sur la carte d’Ariège identifient le **Chemin de la Montagne**. Excluez-le. Choisissez les bornes **116 à 216**, puis **F6** et **R**. Contrôlez les deux raccords et les éventuels avertissements.

**Ctrl+Alt+B** ou **Projet → Voies exclues** permet de localiser une voie, de sélectionner plusieurs lignes ou de les réautoriser. Un clic droit sur le panneau rouge permet aussi de rétablir une voie. Les exclusions sont conservées dans le projet. Un export GPX emporte la géométrie, pas les préférences du routeur.

Les **hachures rouges** signalent les accès privés cartographiés. Seul un glissement peut emprunter une voie privée de catégorie cochée qui n’a pas été exclue manuellement. Un tel passage doit être vérifié. Les lignes droites, les points copiés et les morceaux GPS conservés ne sont pas un contrôle d’accès.

## Comparer et superposer plusieurs GPX

**Ctrl+O** accepte plusieurs fichiers GPX. Vous pouvez aussi les déposer ensemble, donner plusieurs fichiers au lanceur ou utiliser **Ctrl+Alt+O** pour superposer de nouvelles traces au parcours actif. Pour un seul fichier, utilisez **Comparer → Ajouter GPX** ou maintenez **Ctrl** lors du dépôt pour conserver le parcours précédent à l’écran.

```sh
./offroad-qt demonstration/vtt-ariege.gpx demonstration/vtt-ariege-sans-gues.gpx
```

- **Actif** désigne le seul parcours modifié par les outils. Les autres sont dessinés en arrière-plan avec leurs couleurs respectives. Cochez les lignes à montrer. Un double-clic ou **Activer** change le document édité.
- **Écart** compare les longueurs au parcours actif. Les colonnes de montée et de descente incluent les estimations signalées par **≈**. **\*** indique une couverture partielle.
- **Max. VTT / piste** montre le maximum connu de la difficulté technique VTT et du grade de piste. **S?** ou **G?** signifie que la cotation manque. **Coté VTT** donne la part de la distance pour laquelle un niveau S est connu. Une cotation absente ne décrit pas un parcours facile.
- **Revêtu**, **Non revêtu** et **Sol inconnu** représentent des parts de la distance totale. Survolez les cellules pour lire les kilomètres. Contrôlez aussi les gués et les accès privés connus.
- Le **clic droit sur une ligne** change sa couleur ou son nom dans le projet. Pour retirer un document avec son historique, activez-en d’abord un autre. Le fichier sur disque reste intact.

**Ctrl+Maj+D** duplique le document actif avec son historique. Si un aperçu est ouvert, la variante reçoit la proposition et la version précédente est conservée. Le comparateur affiche également les statistiques de l’aperçu avant validation. L’historique de chaque variante évolue ensuite indépendamment. **Ctrl+H** ouvre l’arbre des modifications.

## Sélection rectangulaire

Dans **Détails → Points**, démarrez le rectangle sur le **fond de carte**. Avec une trace ouverte, le geste permet aussi d’entrer directement dans l’éditeur. Maintenez les touches avant d’enfoncer le bouton gauche, puis relâchez la souris au coin opposé.

| Geste | Effet |
|---|---|
| Ctrl + glisser sur le fond | Remplacer la sélection |
| Ctrl + Maj + glisser | Ajouter les points du rectangle |
| Ctrl + Alt + glisser | Soustraire les points du rectangle |
| Ctrl + glisser sur la ligne | Conserver le recalcul en direct |
| Ctrl + clic sur la carte | Insérer un point |
| Maj + glisser sur la carte | Déplacer le fond en mode normal |
| U | Activer ou désactiver le rectangle permanent |

Si le bureau intercepte une combinaison, activez **Rectangle** à droite, choisissez **Remplacer**, **Ajouter** ou **Soustraire** et tracez le cadre sans touche. **V** rend la main au pointeur. **Échap** pendant le glissement annule le geste. Les combinaisons **Ctrl+Maj** et **Ctrl+Alt** fonctionnent aussi en glissant sur le profil d’altitude.

La sélection porte sur les points GPS contenus dans le cadre. Un trait traversant le cadre sans point intérieur ne déplace aucune borne. En cas de doute, zoomez ou utilisez le profil. Le calcul suit l’ordre du GPX, y compris si la trace passe plusieurs fois au même endroit.

**Essai sur Foix.** Sélectionnez une bande au milieu de la boucle, d’ouest en est. L’aller et le retour forment des plages séparées. Ajoutez une deuxième bande, puis soustrayez une bande plus étroite dans la première. La liste et le profil montrent les intervalles retenus. Les distances et le dénivelé affichés à droite excluent les intervalles entre les plages.

Le menu **Plage** choisit celle dont vous ajustez les deux numéros. La croix voisine retire cette plage de la sélection, sans supprimer ses points. **C** cadre toutes les plages. Les commandes qui exigent un seul intervalle sont grisées ou expliquent comment revenir à une sélection simple.

Avec une seule plage, **Couper avant** garde le premier point sélectionné comme départ. **Couper après** garde le dernier comme arrivée. Si **Tous les points** est activé, les cercles blancs restent visibles sur la partie verte à conserver. Les tirets orange et la bande orange du profil indiquent le retrait proposé. Cliquez sur **Appliquer la coupe** à droite ou sur **Annuler** pour reprendre l’édition. La sélection reste disponible dans les deux cas.

## Modifier des plages disjointes

| Commande | Effet |
|---|---|
| Suppr avec plusieurs plages | Retire les plages et laisse des coupures. Les points entre elles restent en place. |
| Maj+Suppr | Retire sans relier, y compris avec une seule plage. |
| Copier → Retirer et relier les voisins en ligne droite | Supprime chaque plage et relie ses voisins locaux. Contrôlez chaque trait direct. |
| Ctrl+Maj+K | Garde la sélection sous forme de tronçons distincts. |
| Ctrl+Alt+S | Exporte les seules plages dans un GPX distinct. |
| R, S ou A | Recalcule, raccourcit ou rattache chaque plage admissible séparément. |
| G | Le filtre GPS prend les plages comme portée initiale. Vérifiez les critères et les bornes protégées. |
| I ou Maj+I | Ajoute les passages indiqués après ou avant chaque plage. Les mêmes positions sont répétées. |

Les aperçus montrent les parties retirées en orange et les nouvelles en vert. Avec **S**, une plage sans gain reste intacte. Une opération sur plusieurs plages se valide en une fois. **Ctrl+Z** annule l’ensemble et restaure la sélection. Sur une seule plage ordinaire, **Suppr** conserve le comportement habituel de jonction directe des voisins.

## Copier et coller entre deux sorties

1. Dans **Comparer**, activez le GPX source. Sélectionnez deux portions puis tapez **Ctrl+C**. Le presse-papiers contient un GPX dans l’ordre du trajet, avec un tronçon par plage. Les repères libres du reste du document sont exclus.
2. Activez le GPX de destination dans le comparateur.
3. Pour ajouter les deux morceaux indépendamment à la fin, utilisez **Ctrl+Maj+V**. Pour remplacer deux passages précis, sélectionnez-les puis tapez **Ctrl+V**.
4. Contrôlez l’aperçu et le nombre de tronçons. Confirmez avec **Ctrl+Entrée** ou annulez avec **Échap**. **Ctrl+X** copie puis propose de retirer la sélection du document source.

Sur un point isolé, **Ctrl+V** insère une portion après le point. Si le presse-papiers contient plusieurs tronçons, ceux-ci peuvent être ajoutés séparément. Le menu **Copier ▾** propose aussi **Coller avant**, **Coller après** et **Remplacer la sélection**.

Une portion unique peut être répétée sur plusieurs destinations. À nombre égal, les tronçons sont associés aux plages dans l’ordre du GPX. Avec plusieurs tronçons et plusieurs plages en nombres différents, le remplacement est refusé. Collez alors en tronçons séparés ou ajustez la sélection.

Les positions copiées restent à leurs coordonnées d’origine. Un collage au milieu d’un autre parcours peut donc créer des liaisons directes très longues. Pour obtenir un raccord sur les chemins, collez en tronçons séparés, ordonnez-les puis utilisez **Ctrl+Alt+J** sur le premier.

## Télécharger le relief IGN

1. Cliquez sur **Relief** ou tapez **Ctrl+Alt+M**. Choisissez le couloir de toute la trace, les plages sélectionnées ou la carte visible. Choisissez **1 m** pour le détail ou **5 m** pour limiter le volume. La marge élargit la couverture de chaque côté.
2. Vérifiez le dossier de dalles et le volume estimé. **Télécharger** récupère les dalles de terrain auprès de l’IGN. Une interruption conserve les dalles terminées. Relancez pour vérifier les fichiers et reprendre. Cochez le remplacement pour actualiser les dalles valides.
3. Fermez la fenêtre pour actualiser le profil sans modifier le GPX. Les mesures existantes sont prioritaires. Pour les altitudes manquantes, l’application essaie la grille locale à 1 m, puis celle à 5 m, puis les données des voies OBF. Les hauteurs indisponibles restent inconnues.
4. Pour écrire les altitudes du MNT, choisissez **Prévisualiser le report**. Par défaut seules les altitudes absentes et couvertes sont complétées. Cochez **Remplacer aussi les altitudes déjà renseignées** pour recalculer les hauteurs existantes. Vous pouvez limiter le report à la sélection.
5. **F9** ouvre le profil proposé. **Ctrl+Entrée** valide. **Ctrl+S** exporte une copie. **Ctrl+Z** restaure les données d’origine. Les latitudes, longitudes, mesures annexes et coupures sont conservées.

**Essai hors réseau routier.** Utilisez le fichier `demonstration/qt/relief-foix.gpx`, trois positions d’exercice sans altitude. Choisissez 1 m, marge 0 m et téléchargez la dalle. Fermez le programme puis rouvrez le GPX sans connexion. Avec l’édition de carte testée, les valeurs sont proches de **386,8 m**, **388,0 m** et **486,9 m**. La trace d’exercice ne constitue pas un itinéraire.

La source est le [MNT IGN RGE ALTI](https://www.data.gouv.fr/datasets/rge-alti-r) en France métropolitaine. La lecture utilise le service [WMS Raster de la Géoplateforme](https://cartes.gouv.fr/aide/fr/guides-utilisateur/utiliser-les-services-de-la-geoplateforme/diffusion/wms-raster/) et la projection [Lambert-93](https://geodesie.ign.fr/files/geodesie/2024-11/representations-planes_v3-0.pdf#page=32). Les demandes décrivent les emprises de dalles de 1 km². Elles révèlent la zone demandée au fournisseur. Aucun GPX ni nom de trace ne lui est envoyé.

Le pas est une distance horizontale de grille. Une hauteur de terrain peut différer d’un tablier de pont, d’un tunnel ou d’un relevé GPS. Les dalles sont externes au projet. Leur dossier standard sous Linux est `~/.local/share/OffRoadQt/relief`, sous réserve des paramètres XDG. Vous pouvez le copier et le choisir avec **Dossier** sur un autre ordinateur.

## Colorer le parcours actif

Le sélecteur **Couleur unie** dans l’en-tête change la lecture du trait. **Ctrl+Alt+C** parcourt les modes. Les autres GPX restent dans les couleurs du comparateur.

- **Pente** utilise une fenêtre d’environ 50 m. Le bleu correspond aux descentes, le vert au voisinage du plat et les teintes chaudes aux montées. Les calculs respectent les coupures et les hauteurs absentes.
- **Niveau VTT** reprend les classes S0 à S6 connues. Une piste G3 n’est pas automatiquement un sentier S3.
- **Revêtement** distingue revêtu, non revêtu et inconnu.
- **Accès** signale les indications disponibles pour le mode de déplacement, les restrictions, les mentions à vérifier et les accès privés. Le bandeau rappelle le profil employé. Passez de **F6** à **F7** pour comparer les accès vélo et moto sur le même tracé. Replier **Détails** conserve le profil choisi. Sur un GPX mixte, le panneau replié restitue le profil de chaque section. Le gris indique une donnée inconnue. Vérifiez les panneaux et l’ouverture réelle des voies.

Sur un relevé GPS sans données de routage, la mention **≈ Voies proches** indique une estimation issue des voies locales. Le programme contrôle la proximité et la direction des segments. Les correspondances trop ambiguës restent inconnues. Après un recalcul partiel, les données des sections calculées restent prioritaires. L’estimation reste disponible sur les portions GPS conservées. Cette analyse ne déplace pas les points et ne transforme pas les données du GPX. Pour rattacher réellement le tracé aux chemins, utilisez **A**.

## Enregistrer et rouvrir un projet

**Projet → Enregistrer le projet** ou **Ctrl+Alt+P** crée un fichier **.orqt**. **Enregistrer le projet sous** conserve une autre version. **Ctrl+Maj+P**, le dépôt du fichier sur la fenêtre ou le lanceur rouvrent le projet.

Le format accepte des projets de 512 Mio au maximum avant compression et des GPX de 32 Mio chacun. Le projet contient les parcours, leurs historiques et branches de rétablissement, les commandes de suppression, les variantes, les notes, la sélection, l’aperçu actif, les brouillons de dessin, les couleurs, la vue et les exclusions. Vous pouvez le rouvrir même si les fichiers GPX sources ont été déplacés.

Les cartes OBF et les dalles de relief restent dans leurs dossiers propres. Les altitudes déjà inscrites dans le parcours sont conservées. Pour le téléphone ou pour partager seulement le résultat, utilisez **Ctrl+S** et vérifiez les repères libres. Un projet contient également les anciennes versions et les chemins des fichiers ouverts.

**Contrôle rapide.** Rouvrez le projet de Foix. Activez le raccourci VTT. **Ctrl+Z** retrouve la boucle de référence dans cette variante. **Ctrl+Y** rétablit le raccourci. Les deux autres lignes restent inchangées.

Cartographie et données des parcours de démonstration © [les contributeurs d’OpenStreetMap](https://www.openstreetmap.org/copyright). Relief © IGN, RGE ALTI.
