package com.automatika.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import androidx.lifecycle.viewmodel.compose.viewModel
import com.automatika.app.ui.AutomatikaTheme
import com.automatika.app.ui.AutomatikaScreen
import com.automatika.app.ui.AutomatikaViewModel
import com.automatika.app.ui.AutomatikaViewModelFactory

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        com.automatika.app.data.StaticContent.appContext = applicationContext
        setContent {
            AutomatikaTheme {
                Surface(modifier = Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
                    val vm: AutomatikaViewModel = viewModel(
                        factory = AutomatikaViewModelFactory(applicationContext),
                    )
                    AutomatikaScreen(vm)
                }
            }
        }
    }
}
