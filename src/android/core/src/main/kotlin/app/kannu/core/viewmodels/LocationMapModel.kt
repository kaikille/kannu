package app.kannu.core.viewmodels

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.kannu.core.client.ChatService
import app.kannu.core.client.KannuError
import app.kannu.core.location.LocationShares
import app.kannu.core.location.LocationSource
import app.kannu.core.location.MapPerson
import app.kannu.core.location.mapPeople
import app.kannu.core.models.Account
import kotlin.time.Duration
import kotlin.time.Duration.Companion.minutes
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The open map of one chat: who shares their location there and where they are. */
class LocationMapModel(
    private val account: Account,
    val groupId: String,
    service: ChatService,
    val locations: LocationSharesModel,
    private val interval: Duration = 10.seconds,
    private val now: () -> Long = System::currentTimeMillis,
) {
    val members = MembersModel(account, groupId, service)
    private var sharers: List<LocationShares.Sharer> by mutableStateOf(emptyList())
    private var nowSeconds by mutableLongStateOf(now() / 1000)

    /** Every member, those who share first. Null until the group was read once. */
    val people: List<MapPerson>? get() = members.members?.let { mapPeople(it, sharers, account.id, nowSeconds) }

    /** Whether another device of the account shares with the group, and not this one. */
    val isSharedElsewhere: Boolean
        get() = sharers.any { it.accountId == account.id } && locations.own.none { it.groupId == groupId }

    /** Why the map could not be opened. It is said once, and tried again. */
    var error: KannuError? by mutableStateOf(null)
    private var hasFailed = false

    /** Asks the relays for the members' positions until the view goes away. */
    suspend fun observe(): Unit = coroutineScope {
        launch { members.observe() }
        launch { locations.changes.collect { if (it == groupId) refresh() } }
        launch { keepOpen() }
        launch {
            while (true) {
                if (locations.source.access != LocationSource.Access.None) locations.measure()
                delay(OWN_INTERVAL)
            }
        }
        try {
            awaitCancellation()
        } finally {
            withContext(NonCancellable) { locations.closeMap() }
        }
    }

    private suspend fun keepOpen() {
        var isOpen = false
        while (true) {
            if (!isOpen) try {
                locations.openMap(groupId)
                isOpen = true
            } catch (error: CancellationException) {
                throw error
            } catch (error: Exception) {
                if (!hasFailed) this.error = KannuError.of(error)
                hasFailed = true
            }
            refresh()
            delay(interval)
        }
    }

    /** What only time changes too: the ages, and who has not been heard of for a day. */
    private suspend fun refresh() {
        sharers = locations.sharers(groupId)
        nowSeconds = now() / 1000
    }

    private companion object {
        /** How often this phone's own position is measured for its own map. */
        val OWN_INTERVAL = 1.minutes
    }
}
