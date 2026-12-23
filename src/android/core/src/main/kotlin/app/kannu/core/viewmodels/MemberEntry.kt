package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.models.Account
import app.kannu.core.models.Member

/** The list of people being added to a group, typed or pasted as npubs. */
class MemberEntry(private val account: Account, private val service: ChatService) {
    enum class Problem { NotAKey, IsYourself, AlreadyListed }

    var reference by mutableStateOf("")
    var members: List<Member> by mutableStateOf(emptyList())
        private set
    var problem: Problem? by mutableStateOf(null)
        private set

    val hasPendingReference: Boolean get() = reference.isNotBlank()

    /** Moves the typed reference into the list. False when it is not a key that can be added. */
    suspend fun add(): Boolean {
        if (!hasPendingReference) return true
        val member = try {
            service.resolveMember(reference)
        } catch (_: KannuError) {
            problem = Problem.NotAKey
            return false
        }
        problem = when {
            member.id == account.id -> Problem.IsYourself
            member in members -> Problem.AlreadyListed
            else -> null
        }
        if (problem != null) return false
        members += member
        reference = ""
        return true
    }

    fun remove(member: Member) {
        members -= member
    }
}
