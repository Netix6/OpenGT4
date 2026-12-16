# Provenance

Bibliothèque de Nations Technologies (NSING) pour le N32G45x, copiée sans modification depuis le pack CMSIS officiel :

- Pack : `NSING.N32G45x_DFP` version 1.0.7 (dépôt Keil), installé par pyOCD.
- SHA-256 du `.pack` : `b4eed0b822131d0563c848f332c914bf558a840b1b4d912d8029e0db148de60a`
- Dossiers repris : `firmware/CMSIS`, `firmware/n32g45x_std_periph_driver`, `firmware/n32g45x_usbfs_driver`.
- Retirés : les fichiers de démarrage Keil et IAR (`startup_n32g45x.s`, `startup_n32g45x_EWARM.s`) et la bibliothèque binaire du tactile (`n32xx_tsc_alg_api.lib`), inutiles ici.

Licence : celle de Nations, en tête de chaque fichier (redistribution permise en gardant l'avis de copyright et l'avertissement).

Ne pas modifier ces fichiers. Ce qui doit changer est copié et adapté hors de `lib/` (par exemple `ld/n32g455re.ld`).
