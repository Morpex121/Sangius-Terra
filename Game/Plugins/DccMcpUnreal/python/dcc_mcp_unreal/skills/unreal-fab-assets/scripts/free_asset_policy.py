"""Fail-closed listing evidence gate. Does not fetch, authenticate or acquire assets."""
from decimal import Decimal, InvalidOperation
from urllib.parse import urlparse
from uuid import UUID


def _text(value, field):
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f'{field} must be a nonempty string')
    return value.strip()


def validate_listing(listing, approval, intended_use, engine_version,
                     acquisition_mode="public_free", actions=None):
    """Validate supplied official evidence; callers must inspect its authenticity."""
    if not isinstance(listing, dict) or not isinstance(approval, dict):
        raise ValueError('Concrete listing evidence and task-scoped approval are required')
    if acquisition_mode not in ('public_free', 'owned_no_new_payment'):
        raise ValueError('Explicit supported acquisition_mode is required')
    use = _text(intended_use, 'intended_use')
    listing_id = _text(listing.get('listing_id'), 'listing_id')
    if str(UUID(listing_id)) != listing_id:
        raise ValueError('listing_id must be a canonical UUID')
    url = _text(listing.get('source_url'), 'source_url')
    if url != f'https://www.fab.com/listings/{listing_id}' and url != f'https://fab.com/listings/{listing_id}':
        raise ValueError('source_url must be the exact official Fab listing URL')
    for key in ('title', 'publisher', 'verified_at', 'license_evidence'):
        _text(listing.get(key), key)
    if listing.get('license_verified') is not True:
        raise ValueError('Unknown or unverified license is rejected')
    if acquisition_mode == 'public_free':
        _validate_public_price(listing)
    else:
        _validate_owned_payment(listing, actions, url)
    license_name = _text(listing.get('license_name'), 'license_name')
    license_url = _text(listing.get('license_url'), 'license_url')
    parsed = urlparse(license_url)
    if parsed.scheme != 'https' or parsed.hostname not in ('fab.com', 'www.fab.com', 'epicgames.com', 'www.epicgames.com', 'creativecommons.org', 'www.creativecommons.org') or parsed.username or parsed.password:
        raise ValueError('An official license terms URL is required')
    if listing.get('intended_use') != use or listing.get('intended_use_permitted') is not True:
        raise ValueError('License must explicitly permit the exact intended use')
    versions = listing.get('supported_engine_versions')
    if not isinstance(versions, list) or engine_version not in versions:
        raise ValueError('Exact engine compatibility must be verified')
    required_approval = {'listing_id': listing_id, 'license_name': license_name,
                         'license_url': license_url, 'intended_use': use, 'approved': True}
    result = {'listing_id': listing_id, 'source_url': url, 'license_name': license_name,
              'license_url': license_url, 'intended_use': use,
              'evidence_verified_by_caller': True, 'acquisition_performed': False}
    if acquisition_mode == 'public_free':
        required_approval['price_amount'] = '0'
        result['price_amount'] = '0'
    else:
        basis = listing.get('no_new_payment_basis', 'zero_amount')
        required_approval.update(source_url=url, acquisition_mode=acquisition_mode,
                                 actions=actions)
        result.update(acquisition_mode=acquisition_mode, actions=list(actions))
        if basis == 'zero_amount':
            required_approval['no_new_payment_amount'] = '0'
        if basis == 'nonmonetary_entitlement' or 'no_new_payment_basis' in approval:
            required_approval['no_new_payment_basis'] = basis
        if 'no_new_payment_basis' in listing or basis == 'nonmonetary_entitlement':
            result['no_new_payment_basis'] = basis
        if 'no_new_payment_amount' in approval:
            _validate_zero_payment(approval['no_new_payment_amount'])
        if 'no_new_payment_amount' in listing:
            result['no_new_payment_amount'] = '0'
        if 'no_new_payment_currency' in listing:
            result['no_new_payment_currency'] = listing['no_new_payment_currency']
    if any(approval.get(k) != v or (k == 'approved' and approval.get(k) is not True) for k, v in required_approval.items()):
        raise ValueError('Approval must bind exact listing, license, use, payment mode and actions')
    _text(approval.get('user_approval_evidence'), 'user_approval_evidence')
    return result


def _validate_public_price(listing):
    _text(listing.get('price_evidence'), 'price_evidence')
    if listing.get('price_verified') is not True:
        raise ValueError('Unknown or unverified price/license is rejected')
    amount = listing.get('price_amount')
    if isinstance(amount, bool) or not isinstance(amount, (str, int, float)):
        raise ValueError('price_amount must be an explicit numeric zero')
    try:
        price = Decimal(str(amount))
    except InvalidOperation as exc:
        raise ValueError('Ambiguous price is rejected') from exc
    if not price.is_finite() or price != 0:
        raise ValueError('Only verified zero-price listings are permitted')
    if listing.get('price_status') != 'free' or listing.get('currency') not in ('USD', 'EUR', 'GBP', 'JPY', 'CNY', 'KRW', 'CAD', 'AUD'):
        raise ValueError('Price status/currency is unknown or ambiguous')
    license_fee = listing.get('license_fee_amount')
    if isinstance(license_fee, bool) or not isinstance(license_fee, (str, int, float)):
        raise ValueError('License fee must be verified explicit zero')
    try:
        fee = Decimal(str(license_fee))
    except InvalidOperation as exc:
        raise ValueError('Unknown license fee is rejected') from exc
    if not fee.is_finite() or fee != 0:
        raise ValueError('Paid licenses are prohibited even for free downloads')


def _validate_owned_payment(listing, actions, source_url):
    # Ownership is not permission to act: each requested action needs current evidence.
    if (not isinstance(actions, list) or not actions or
            any(not isinstance(a, str) or a not in ('download', 'add_to_project', 'import') for a in actions) or
            len(set(actions)) != len(actions)):
        raise ValueError('Owned mode requires distinct download/add_to_project/import actions')
    if listing.get('ownership_verified') is not True:
        raise ValueError('Official owned status must be verified')
    _text(listing.get('ownership_evidence'), 'ownership_evidence')
    if listing.get('ownership_source_url') != source_url:
        raise ValueError('Ownership evidence must bind the exact official listing URL')
    _text(listing.get('license_full_text_evidence'), 'license_full_text_evidence')
    if listing.get('no_new_payment_verified') is not True:
        raise ValueError('No new payment must be explicitly verified for the requested actions')
    basis = listing.get('no_new_payment_basis', 'zero_amount')
    if basis not in ('zero_amount', 'nonmonetary_entitlement'):
        raise ValueError('Unknown no_new_payment_basis')
    if basis == 'zero_amount' or 'no_new_payment_amount' in listing:
        _validate_zero_payment(listing.get('no_new_payment_amount'))
    if basis == 'zero_amount' or 'no_new_payment_currency' in listing:
        if listing.get('no_new_payment_currency') not in ('USD', 'EUR', 'GBP', 'JPY', 'CNY', 'KRW', 'CAD', 'AUD'):
            raise ValueError('New payment currency is unknown or ambiguous')
    evidence = listing.get('no_new_payment_evidence')
    if not isinstance(evidence, dict) or set(evidence) != set(actions):
        raise ValueError('No-new-payment evidence must cover exactly the requested actions')
    for action in actions:
        if basis == 'nonmonetary_entitlement':
            item = evidence[action]
            if not isinstance(item, dict) or item.get('no_charge') is not True or item.get('no_checkout') is not True:
                raise ValueError('Official nonmonetary action evidence must verify no charge and no checkout')
            _text(item.get('official_evidence'), 'no_new_payment_evidence.' + action + '.official_evidence')
        else:
            _text(evidence[action], 'no_new_payment_evidence.' + action)


def _validate_zero_payment(amount):
    if isinstance(amount, bool) or not isinstance(amount, (str, int, float)):
        raise ValueError('no_new_payment_amount must be an explicit numeric zero')
    try:
        payment = Decimal(str(amount))
    except InvalidOperation as exc:
        raise ValueError('Ambiguous new payment is rejected') from exc
    if not payment.is_finite() or payment != 0:
        raise ValueError('New payment is prohibited')
