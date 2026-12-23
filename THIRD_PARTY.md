# CSHA256

Source: [FromHDDtoSSD/SorachanCoin-qt](https://github.com/FromHDDtoSSD/SorachanCoin-qt/tree/caf4703c85bdbd2556e0b786478dfcc99cac3c0b/src/crypto), revision `caf4703c85bdbd2556e0b786478dfcc99cac3c0b`. The upstream MIT notice is preserved in [COPYING](COPYING).

- [sha256.cpp](https://github.com/FromHDDtoSSD/SorachanCoin-qt/blob/caf4703c85bdbd2556e0b786478dfcc99cac3c0b/src/crypto/sha256.cpp) supplies the original portable rounds, compression function, initialization, streaming logic and padding.
- [sha256.h](https://github.com/FromHDDtoSSD/SorachanCoin-qt/blob/caf4703c85bdbd2556e0b786478dfcc99cac3c0b/src/crypto/sha256.h) supplies the class interface.

Copyright (c) 2014-2018 The Bitcoin Core developers  
Copyright (c) 2018-2021 The SorachanCoin Developers

SS256 calls the scalar transform directly. It omits CPU dispatch, assembly, double-SHA-256 routines, upstream internal tests and wallet-specific includes. Local byte-order helpers replace the platform headers. Write handles zero-length input before pointer arithmetic and tests available space by subtraction. The buffer starts zeroed. Clean uses volatile stores and resets the byte count. The application starts each calculation with the standard SHA-256 initial state. SS256 v0.2.0 adds a constructor to restore a pre-finalization checkpoint, optional post-write state and buffer outputs, and buffer clearing in Reset. The original two-argument Write remains available. The test suite is separate from the library.

The Windows executable embeds the notices from LICENSE and COPYING plus the source file credits for distribution as a single file.

## Application icon

[FromHDDtoSSD](https://fromhddtossd.iuec.co.jp/) publishes [favicon-iuec.png](https://fromhddtossd.iuec.co.jp/favicon-iuec.png) as its 192 × 192 site icon. The original PNG is in `res/favicon-iuec.png`. The Windows icon in `res/ss256.ico` contains multiple sizes of the same artwork. This attribution conveys no additional rights to the IUEC branding.
