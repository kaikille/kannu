package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.GroupEvent
import app.kannu.core.models.GroupMember
import kotlin.time.Duration
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.onSubscription

/** Who is in a group now. */
class MembersModel(
    val account: Account,
    private val groupId: String,
    private val service: ChatService,
    private val retryInterval: Duration = 1.seconds,
) {
    /** Null until the first list has come. */
    var members: List<GroupMember>? by mutableStateOf(null)
        private set
    var error: KannuError? by mutableStateOf(null)

    /** Reads the list, and again at each change of the group, until the view goes away. */
    suspend fun observe() {
        service.groupEvents
            .onSubscription {
                load()
                while (members == null) {
                    untilRead(retryInterval) { error }
                    load()
                }
            }
            .filter { it.accountId == account.id && it.groupId == groupId }
            .filter { it.payload !is GroupEvent.Payload.Message }
            .collect { load() }
    }

    private suspend fun load() {
        try {
            members = service.members(groupId, account)
                .sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER, GroupMember::displayName))
        } catch (error: KannuError) {
            this.error = error
        }
    }
}
