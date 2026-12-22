const API = "";

        let selectedNetwork = null;
        let streamActive = false;
        let streamBusy = false;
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
