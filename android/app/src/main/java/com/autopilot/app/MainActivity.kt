package com.autopilot.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import androidx.lifecycle.viewmodel.compose.viewModel
import com.autopilot.app.ui.AutopilotTheme
import com.autopilot.app.ui.AutopilotScreen
import com.autopilot.app.ui.AutopilotViewModel
import com.autopilot.app.ui.AutopilotViewModelFactory

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        com.autopilot.app.data.StaticContent.appContext = applicationContext
        setContent {
            AutopilotTheme {
                Surface(modifier = Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
                    val vm: AutopilotViewModel = viewModel(
                        factory = AutopilotViewModelFactory(applicationContext),
                    )
                    AutopilotScreen(vm)
                }
            }
        }
    }
}
