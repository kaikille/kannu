package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.MemberOutcome

class NewGroupModel(private val account: Account, private val service: ChatService) {
    var name by mutableStateOf("")
    val entry = MemberEntry(account, service)
    var isCreating by mutableStateOf(false)
        private set

    /** Set once the group exists. */
    var createdGroupId: String? by mutableStateOf(null)
        private set

    /** The named accounts that could not be added, after a try. */
    var notAdded: List<MemberOutcome> by mutableStateOf(emptyList())
        private set
    var error: KannuError? by mutableStateOf(null)

    val canCreate: Boolean get() = !isCreating && name.isNotBlank()

    suspend fun create() {
        if (!canCreate) return
        isCreating = true
        try {
            if (!entry.add()) return
            val creation = service.createGroup(name.trim(), entry.members, account)
            notAdded = creation.outcomes.filter { it.status != MemberOutcome.Status.Added }
            createdGroupId = creation.groupId
        } catch (error: KannuError) {
            this.error = error
        } finally {
            isCreating = false
        }
    }
}

class InviteModel(
    private val account: Account, private val groupId: String, private val service: ChatService,
) {
    val entry = MemberEntry(account, service)
    var isInviting by mutableStateOf(false)
        private set
    var isDone by mutableStateOf(false)
        private set
    var notAdded: List<MemberOutcome> by mutableStateOf(emptyList())
        private set
    var error: KannuError? by mutableStateOf(null)

    val canInvite: Boolean
        get() = !isInviting && (entry.members.isNotEmpty() || entry.hasPendingReference)

    suspend fun invite() {
        if (!canInvite) return
        isInviting = true
        try {
            if (!entry.add()) return
            val outcomes = service.invite(entry.members, groupId, account)
            notAdded = outcomes.filter { it.status != MemberOutcome.Status.Added }
            isDone = notAdded.isEmpty()
        } catch (error: KannuError) {
            this.error = error
        } finally {
            isInviting = false
        }
    }
}
