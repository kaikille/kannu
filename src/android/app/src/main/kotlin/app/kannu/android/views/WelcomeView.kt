package app.kannu.android.views

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.text.input.TextFieldState
import androidx.compose.foundation.text.input.clearText
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedSecureTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import app.kannu.android.R
import app.kannu.core.viewmodels.SessionModel

@Composable
fun WelcomeView(session: SessionModel) {
    val command = rememberCommands()
    var showsSignIn by rememberSaveable { mutableStateOf(false) }
    // Not a saveable state: Android would keep the key outside the app's memory.
    val secretKey = remember { TextFieldState() }
    fun closeSignIn() {
        secretKey.clearText()
        showsSignIn = false
    }
    fun signIn() {
        val key = secretKey.text.toString()
        secretKey.clearText()
        command { session.signIn(key) }
    }
    BackHandler(showsSignIn) { closeSignIn() }

    Scaffold { padding ->
        Box(Modifier.fillMaxSize().padding(padding).imePadding(), contentAlignment = Alignment.Center) {
            Column(
                Modifier.verticalScroll(rememberScrollState()).widthIn(max = 420.dp).padding(24.dp),
                verticalArrangement = Arrangement.spacedBy(16.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Icon(
                    painterResource(R.drawable.ic_forum), contentDescription = null, Modifier.size(56.dp),
                    tint = MaterialTheme.colorScheme.primary)
                Text(
                    stringResource(R.string.app_name), Modifier.semantics { heading() },
                    style = MaterialTheme.typography.displaySmall)
                Text(
                    stringResource(R.string.welcome_text), color = MaterialTheme.colorScheme.onSurfaceVariant,
                    textAlign = TextAlign.Center)
                if (showsSignIn) {
                    OutlinedSecureTextField(
                        secretKey, Modifier.fillMaxWidth(),
                        label = { Text(stringResource(R.string.secret_key_field)) },
                        keyboardOptions = KeyboardOptions(
                            autoCorrectEnabled = false, keyboardType = KeyboardType.Password,
                            imeAction = ImeAction.Go),
                        onKeyboardAction = { if (secretKey.text.isNotEmpty()) signIn() })
                    Button(
                        ::signIn, Modifier.fillMaxWidth(),
                        enabled = secretKey.text.isNotEmpty() && !session.isWorking,
                    ) { Text(stringResource(R.string.sign_in)) }
                    TextButton(::closeSignIn, Modifier.fillMaxWidth()) { Text(stringResource(R.string.back)) }
                } else {
                    Button(
                        { command { session.createAccount() } }, Modifier.fillMaxWidth(),
                        enabled = !session.isWorking,
                    ) { Text(stringResource(R.string.welcome_create)) }
                    TextButton(
                        { showsSignIn = true }, Modifier.fillMaxWidth(), enabled = !session.isWorking,
                    ) { Text(stringResource(R.string.welcome_sign_in)) }
                }
                if (session.isWorking) Progress()
            }
        }
    }
}
