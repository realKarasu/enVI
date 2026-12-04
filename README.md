<p align="center">
  <img src="menu/viper/crates/viper/menu/banner.jpg" alt="enVI" width="820">
</p>

<p align="center">
  <b>Couche de compatibilité Xbox Series pour PC Windows, pensée pour les cartes AMD Radeon.</b><br>
  Un launcher en un clic, un menu de mods intégré (F4), et la manette DualSense reconnue sans DS4Windows.
</p>

<p align="center">
  <a href="../../releases/latest"><b>Télécharger</b></a> ·
  <a href="#installation">Installation</a> ·
  <a href="#le-launcher">Launcher</a> ·
  <a href="#commandes">Commandes</a> ·
  <a href="#problèmes-fréquents">Problèmes fréquents</a>
</p>

---

> **Aucun contenu de jeu ici.** Ni ce dépôt ni ses releases ne contiennent de fichier du jeu : vous utilisez votre propre copie.

## Configuration requise

| | Minimum | Recommandé |
|---|---|---|
| Carte graphique | AMD RX 6000 (RDNA2) | RX 7000 ou RX 9000 |
| Mémoire vidéo | 8 Go | 16 Go ou plus |
| Mémoire vive | 16 Go, fichier d'échange sur SSD | 32 Go |
| Système | Windows 10 64 bits | Windows 11 |
| Pilote | AMD Adrenalin à jour | AMD Adrenalin à jour |

Les cartes NVIDIA et Intel ne sont pas prises en charge. Installez aussi le runtime **Visual C++ 2015-2022 x64** s'il manque.

## Installation

1. Téléchargez le dernier zip dans les [Releases](../../releases/latest).
2. Extrayez le dossier `enVI` **dans le dossier de votre jeu**, celui qui contient `MicrosoftGame.Config`. Le jeu doit être sur un SSD.
3. Lancez **`enVI Launcher.exe`** dans ce dossier `enVI`.
4. La première fois, cliquez sur **Warm Shaders** et attendez la fin : les shaders sont compilés une fois pour toutes, le jeu ne saccade plus ensuite.
5. Cliquez sur **JOUER**.

Le launcher trouve le jeu tout seul quand le dossier `enVI` est rangé dedans. Sinon, ouvrez **Paramètres › Dossier & Avancé › Dossier du jeu** et choisissez-le avec **Parcourir...**.

> Lancez toujours le jeu par le launcher, jamais `enVI.exe` directement : c'est le launcher qui choisit les bons réglages pour votre PC.

## Le launcher

Au démarrage, le launcher détecte votre carte graphique, sa mémoire, la mémoire vive et le processeur, puis choisit un profil adapté (objectif : 30 images par seconde stables). Vos choix sont enregistrés à côté du launcher.

**Graphismes & Performance**

| Réglage | Rôle |
|---|---|
| Qualité | Budget de mémoire vidéo et taille des textures. *Auto* s'adapte à votre carte |
| Profil Console | Series S (plus léger) ou Series X (plus lourd, demande 32 Go de RAM et 16 Go de VRAM) |
| Cible d'images par seconde | 30 verrouillé, 30 + Frame Generation, ou non bridé (instable) |
| AMD FidelityFX Super Resolution | FSR 4 ou FSR 3, choisi automatiquement selon la carte |
| Frame Generation | Double les images affichées (FSR 3 ou FSR 4) |
| AMD Radeon Anti-Lag 2 | Réduit la latence, désactivé si la Frame Generation est active |
| Ray Tracing | Désactivé par défaut (coûteux) |
| Mode Performance | Profil 8 Go de VRAM / 16 Go de RAM |

**Affichage & Jeu**

| Réglage | Rôle |
|---|---|
| Support Ultrawide | Adapte l'image et l'interface en 21:9 et 32:9 (mod VI-Ultrawide, téléchargé une fois) |
| Clavier et souris PC | Commandes PC natives, activées par défaut |
| Lancer avec les mods Viper (menu F4) | Active le menu de mods enVI dans le jeu |

**Outils & Shaders**

| Bouton | Rôle |
|---|---|
| Warm Shaders | Compile les shaders à l'avance. À refaire après chaque mise à jour |
| Fix Shaders | Met le cache de shaders de côté pour repartir de zéro (puis Warm Shaders) |
| Importer Save | Importe une sauvegarde depuis un zip |
| Ouvrir Logs | Ouvre le dossier des journaux (un par lancement) |

## Le menu enVI (F4)

Cochez **Lancer avec les mods Viper** dans le launcher, puis appuyez sur **F4** en jeu.

- **Joueur** : santé, invincibilité, niveau de recherche, argent.
- **Armes** : recherche d'arme, munitions, limite d'emplacements.
- **Véhicules** : apparition, réparation, sorties du véhicule.
- **Monde** : heure, météo, téléportation.
- **Raccourcis** : F5 fait apparaître un véhicule, F6 donne les armes, F7 efface la recherche, F8 l'empêche, F9 rend invincible.

Le fichier original du jeu n'est jamais modifié : le launcher prépare une copie moddée à côté. Les sources du menu sont dans [`menu/`](menu/).

## Manettes

- **Manette Xbox** : branchez et jouez.
- **DualSense et DualSense Edge** : en USB ou en Bluetooth, **sans DS4Windows**. La barre lumineuse s'allume et les vibrations fonctionnent. Le pavé tactile et le bouton Create font « Affichage », Options fait « Menu ».

Si vous gardez DS4Windows, ajoutez `JAXE_DUALSENSE=0` dans **Switches avancés** pour éviter que la manette soit vue deux fois.

## Commandes

Cliquez dans la fenêtre du jeu pour activer la visée à la souris. Les lettres sont celles marquées sur les touches, y compris en AZERTY (W, A, S, D pour se déplacer).

| Touche | Action | Manette |
|---|---|---|
| W A S D | Se déplacer | Stick gauche |
| Souris | Regarder (F2 active ou coupe la souris, Échap libère le curseur) | Stick droit |
| Clic gauche | Tirer / frapper | RT / R2 |
| Clic droit | Viser | LT / L2 |
| Molette, Tab | Roue des armes | LB / L1 |
| Maj | Sprint | A / Croix |
| Espace | Sauter / grimper | X / Carré |
| R | Recharger / corps à corps | B / Rond |
| F | Monter / descendre d'un véhicule | Y / Triangle |
| Q | Se mettre à couvert / frein à main | RB / R1 |
| Ctrl | S'accroupir / klaxon | L3 |
| E, flèche droite | Interagir | Croix directionnelle droite |
| M, flèche haut | Téléphone | Croix directionnelle haut |
| V | Changer de caméra | View / Create |
| Échap, P | Pause / carte | Menu / Options |
| F3 | Compteur d'images et statistiques | |
| F4 | Menu enVI | |
| F11 ou Alt+Entrée | Plein écran sans bordure | |

**En véhicule** : W pour accélérer, S pour freiner ou reculer, clic droit maintenu pour viser, clic gauche pour tirer, F pour descendre.

## Problèmes fréquents

- **Écran noir ou plantage au lancement** : mettez à jour le pilote AMD et installez le runtime Visual C++ 2015-2022 x64. Regardez le dernier fichier `logs\run-*.log`.
- **Saccades dans les nouvelles zones** : relancez **Warm Shaders**. Après une mise à jour, si l'image est cassée : **Fix Shaders** puis **Warm Shaders**.
- **Le jeu se ferme en pleine partie (mémoire)** : passez le Profil Console en Series S et la Qualité en Low, et vérifiez que le fichier d'échange est sur un SSD, géré par le système.
- **La DualSense ne répond pas** : fermez DS4Windows (ou ajoutez `JAXE_DUALSENSE=0`), puis rebranchez la manette.
- **Signaler un bug** : joignez le `run-*.log` et le `settings-*.txt` du même lancement (bouton **Ouvrir Logs**).

## Compiler depuis les sources

Pour les développeurs : Rust avec la chaîne MSVC (jamais `-gnu`).

```powershell
cargo xtask agility                       # une fois par clone
$env:RUSTFLAGS = "-C target-cpu=x86-64-v3"
cargo build --release --offline --locked -p jaxe
cargo test --offline --locked -p xtask    # avant chaque commit
cargo xtask policy
```

Le menu se compile à part, voir [menu/README.md](menu/README.md). Architecture : [docs/architecture.md](docs/architecture.md). Règles sur les fichiers acceptés : [docs/asset-policy.md](docs/asset-policy.md).

## Licence

enVI est basé sur l'ancien projet Jaxe, qui n'existe plus.

GPL-3.0, voir [LICENSE](LICENSE). Les composants tiers fournis dans les releases (AMD FidelityFX, D3D12 Agility SDK) gardent leur propre licence. Projet indépendant, sans lien avec Microsoft ni AMD.
