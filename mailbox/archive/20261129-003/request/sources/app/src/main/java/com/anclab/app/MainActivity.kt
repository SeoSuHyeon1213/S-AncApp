package com.anclab.app

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.runtime.getValue
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.anclab.app.ui.AncScreen
import com.anclab.app.ui.AncTheme
import com.anclab.app.ui.AncViewModel

class MainActivity : ComponentActivity() {

    private val viewModel: AncViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            AncTheme {
                val state by viewModel.state.collectAsStateWithLifecycle()
                val permissionLauncher = rememberLauncherForActivityResult(
                    ActivityResultContracts.RequestPermission()
                ) { granted ->
                    if (granted) viewModel.start()
                    else viewModel.showMessage("마이크 권한이 없으면 실험을 시작할 수 없습니다.")
                }
                val exportLauncher = rememberLauncherForActivityResult(
                    ActivityResultContracts.CreateDocument("text/csv")
                ) { uri -> viewModel.exportRecording(uri) }
                AncScreen(
                    state = state,
                    viewModel = viewModel,
                    onExportRequested = { viewModel.prepareExport()?.let { exportLauncher.launch(it) } },
                    onStartRequested = {
                        val granted = ContextCompat.checkSelfPermission(
                            this, Manifest.permission.RECORD_AUDIO
                        ) == PackageManager.PERMISSION_GRANTED
                        if (granted) viewModel.start()
                        else permissionLauncher.launch(Manifest.permission.RECORD_AUDIO)
                    },
                )
            }
        }
    }

    override fun onStop() {
        super.onStop()
        // 백그라운드 마이크 사용/의도치 않은 출력 방지
        if (!isChangingConfigurations && viewModel.state.value.running) {
            viewModel.stop("앱이 백그라운드로 전환되어 중지했습니다.")
        }
    }
}
