package app.kannu.core.location

import app.kannu.core.models.GroupMember

/** A member of a group beside its map. */
data class MapPerson(
    val accountId: String,
    val name: String,
    val isOwn: Boolean = false,
    val isSharing: Boolean = false,
    /** The share's end in seconds since 1970. Null for one that runs until the person stops it. */
    val until: Long? = null,
    val position: Position? = null,
    /** How old the position is, in seconds. */
    val age: Long = 0,
    /** Whether a share that was announced a day ago or longer has no position to show. */
    val isSilent: Boolean = false,
)

/**
 * The group's members as the map lists them: those who share first, the person's own account first
 * among them, and otherwise in the group's order. [now] is in seconds since 1970.
 */
fun mapPeople(
    members: List<GroupMember>, sharers: List<LocationShares.Sharer>, ownId: String, now: Long,
): List<MapPerson> = members.map { member ->
    val person = MapPerson(member.id, member.displayName, isOwn = member.id == ownId)
    val sharer = sharers.find { it.accountId == member.id } ?: return@map person
    person.copy(
        isSharing = true, until = sharer.until, position = sharer.position, age = sharer.age,
        isSilent = sharer.position == null && now - sharer.announcedAt >= PositionEvent.LIFETIME)
}.sortedBy { if (!it.isSharing) 2 else if (it.isOwn) 0 else 1 }
