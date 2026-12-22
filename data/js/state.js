const API = "";

        let selectedNetwork = null;
        let streamActive = false;
        let streamBusy = false;
        // Растёт при каждом запуске, чтобы отбрасывать устаревшие ответы статуса.
        let streamGeneration = 0;
        let streamRecoveryInProgress = false;
        let statusRefreshInProgress = false;
        let scanInProgress = false;
        let settingsInProgress = false;
        let settingsPending = false;
        let orientationInProgress = false;
        let flashChanging = false;

        let horizontalMirror = false;
        let verticalFlip = false;

        const cameraImage = document.getElementById("cameraImage");
        const cameraPlaceholder = document.getElementById("cameraPlaceholder");
